#include <Logging/Logger.h>
#include "Dungeon.h"
#include "InstanceContent.h"
#include "InstanceObjectCache.h"
#include <DatCategories/InstanceObjectParser.h>

#include <Actor/AreaObject.h>
#include <Actor/BNpc.h>
#include <Actor/SubActor.h>
#include <DatCategories/InstanceObject.h>
#include <Manager/MgrUtil.h>
#include <Network/PacketDef/Zone/ServerZoneDef.h>
#include <WorldServer.h>
#include <Action/Action.h>
#include <Action/NpcTiming.h>
#include <Action/ActionResultBuilder.h>
#include <Actor/EventObject.h>
#include <Actor/Player.h>
#include <Event/EventHandler.h>
#include <AI/Controller/Controller.h>
#include <Encounter/Encounter.h>
#include <Encounter/Timepoint.h>
#include <Manager/ActionMgr.h>
#include <Manager/PlayerMgr.h>
#include <Navi/NaviProvider.h>
#include <Network/CommonActorControl.h>
#include <Network/Util/PacketUtil.h>
#include <Service.h>
#include <Random/RNGMgr.h>
#include <StatusEffect/StatusEffect.h>
#include <Util/UtilMath.h>
#include <Network/PacketWrappers/NpcSpawnPacket.h>
#include <Network/PacketWrappers/ActorCastPacket.h>
#include <xiv_offline/OfflineMode.h>
#include <xiv_offline/OfflineParty.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <utility>

namespace Sapphire::World
{
  namespace
  {
    // Brayflox has five permanent checkmarks. The key is shared and consumed
    // by opening the headgate, while the meeting stays checked for the run.
    enum LongstopObjective : uint8_t { Ally = 1, Runstop = 2, Mudstop = 4, Heart = 8, Aiatar = 16 };
    // Whistle, Bang Toss, takeoff and missile launch have scripted effects. Emit the action
    // packet directly so the combat handler doesn't reject a zero-potency cast.
    void playScriptedAction( InstanceContent& area, const Entity::BNpcPtr& source,
                             uint32_t action, const Entity::BNpcPtr& target )
    {
      Action::ActionResultBuilder result( source, action, 1.f, area.getNextActionResultId(), 0 );
      result.setMainTarget( target->getId() );
      result.sendActionResults( { target } );
    }

    void goblinYell( InstanceContent& area, Entity::BNpc& speaker, uint32_t row )
    {
      for( const auto& [ id, player ] : area.getPlayers() )
      {
        auto packet = Network::Packets::makeZonePacket< Network::Packets::WorldPackets::Server::FFXIVIpcNpcYell >( player->getId() );
        packet->data().ActorId = speaker.getId();
        packet->data().UnknownId = speaker.getBNpcNameId();
        packet->data().NpcYellRowId = row;
        Manager::server().queueForPlayer( player->getCharacterId(), packet );
      }
    }

    constexpr uint32_t Doom = 210;
    constexpr uint32_t DamageUp = 61;
    constexpr std::array< const char*, 6 > BlueFlames{
      "Blueflame", "Blueflame_1", "Blueflame_2", "HoundFire0", "HoundFire1", "HoundFire2"
    };
    // Haukke's tiny keys are spendable. The next director byte holds
    // permanent objective bits, independent of doors and shortcut checkpoints.
    enum ManorVar : uint8_t { TinyKeys = 0, ManorObjectives = 1 };
    enum ManorObjective : uint8_t { GreenKey = 1, YellowKey = 2, BloodyParchment = 4, Amandine = 8 };
    constexpr std::array< const char*, 4 > Lamps{ "Voidlamp", "Voidlamp_1", "Voidlamp_2", "Voidlamp_3" };

    void setLamp( Entity::EventObject& lamp, bool lit )
    {
      lamp.setAnimation( lit ? 6 : 12 );
      lamp.setHidden( !lit );
    }

    std::set< Entity::GameObjectPtr > dungeonParty( InstanceContent& area )
    {
      std::set< Entity::GameObjectPtr > targets;
      for( const auto& [ id, player ] : area.getPlayers() )
      {
        targets.insert( player );
        OfflineParty::addActionTargets( *player, targets, false, false );
      }
      return targets;
    }
    constexpr std::array< const char*, 3 > Tiles{ "PurificationWest", "PurificationSouth", "PurificationEast" };
    constexpr std::array< const char*, 3 > JurorPanels{ "JurorWest", "JurorSouth", "JurorNorth" };
    constexpr std::array< const char*, 4 > Verges{ "VergeNW", "VergeNE", "VergeSW", "VergeSE" };

    struct Plate
    {
      const char* fight;
      const char* panel;
      uint32_t head;
      const char* sideDoor;
    };
    constexpr Plate Plates[] = {
      { "FirstSeal", "FirstPanel", 4002765, nullptr },
      { "FruitSeal", "FruitPanel", 4002776, "Sealeddoor_1" },
      { "FlameSeal", "FlamePanel", 4002777, "Sealeddoor_2" },
      { "WealthSeal", "WealthPanel", 4002824, nullptr },
      { "AetherSeal", "AetherPanel", 4002827, nullptr }
    };

    struct Relic
    {
      const char* name;
      const char* pedestal;
      const char* door;
    };
    constexpr Relic Relics[] = {
      { "TheHelmofMight", "Stonepedestal_3", "DoortotheVaultofSteel" },
      { "TheGemofAffluence", "Stonepedestal_2", "DoortotheVaultofWealth" },
      { "TheFlameofMagic", "Stonepedestal", "DoortotheVaultofAether" },
      { "TheFruitofKnowledge", "Stonepedestal_1", "DoortotheVaultofSecrets" }
    };

    bool onPanel( const Common::Vector3& actor, const Common::Vector3& panel, float radius = 3.f )
    {
      auto delta = actor - panel;
      return std::abs( delta.y ) < 5.f && delta.x * delta.x + delta.z * delta.z <= radius * radius;
    }

    // VFX 127 needs a body on 3.3. Give this area a client-only, untargetable
    // cast helper appearance. Deep Freeze never enters the combat status list.
    class IsgebindIce final : public Entity::AreaObject
    {
    public:
      IsgebindIce( uint32_t actorId, uint32_t action, const Entity::BNpcPtr& boss,
                   const Entity::BNpcPtr& helper, const Common::Vector3& pos, uint64_t expires ) :
        Entity::AreaObject( actorId, action, 30, 0, 5.f, boss, pos ),
        m_helper( helper ), m_expires( expires )
      {
      }

      void spawn( Entity::PlayerPtr pTarget ) override
      {
        const auto now = Common::Util::getTimeMs();
        if( now >= m_expires || pTarget->hasSpawnedActor( getId() ) )
          return;
        auto helper = m_helper.lock();
        if( !helper || !pTarget->canSpawnGroup( 1 ) )
          return;

        Entity::SubActor part{};
        part.actorId = getId();
        part.pos = getPos();
        auto packet = std::make_shared< Network::Packets::WorldPackets::Server::NpcSpawnPacket >(
          *helper, *pTarget, &part );
        auto& data = packet->data();
        data.LayoutId = 0;
        // The base supplies the 5x scale. The invisible model anchors the
        // crystals at the impact point without showing the base's own model.
        data.NpcId = 487;
        data.ModelCharaId = 669;
        data.Status[ 0 ].Id = 487; // Deep Freeze
        data.Status[ 0 ].Time = static_cast< float >( m_expires - now ) / 1000.f;
        data.Status[ 0 ].Source = getOwnerId();
        Manager::server().queueForPlayer( pTarget->getCharacterId(), packet );
      }

      void despawn( Entity::PlayerPtr pTarget ) override
      {
        pTarget->freePlayerSpawnId( getId() );
      }

    private:
      std::weak_ptr< Entity::BNpc > m_helper;
      uint64_t m_expires;
    };
  }

  void Dungeon::openGate( const std::string& name )
  {
    auto gate = m_instance.getEObjByName( name );
    if( m_instance.getInstanceContentId() == 13 && ( name == "CellGate" || name == "Grandhallgate" ) )
      gate->setState( eDoorState::Open );
    if( m_instance.getInstanceContentId() == 15 )
    {
      // Send the local transition and retain the animation mask for players
      // who enter range later. The second key often drops outside gate range.
      if( name == "unknown_13" ) // emp_022_01a, first identification key
      {
        gate->setState( 17 ); // opened
        gate->setAnimation( 1u << 7 );
      }
      else if( name == "unknown_17" ) // emp_022_01a, final hit from Cid
      {
        // The group owns the entire break sequence, including the rubble.
        // Hiding the gate or starting a second timeline interrupts it.
        gate->setState( 10 ); // destroy
        gate->setCollisionEnabled( false );
        m_completed.insert( name );
        return;
      }
      else if( name == "unknown_21" || name == "unknown_19" ) // emp_003_03d
      {
        // The resting pose alone leaves a solid threshold. Play the open
        // timeline (second slot) and use the group's own opened state.
        gate->setAnimation( 1u << 2 );
        gate->setState( 7 );
      }
      gate->setHideMask( 7 );
    }
    gate->setBarrier( false );
    m_completed.insert( name );
  }

  void Dungeon::meetPathfinder( Entity::Player& player )
  {
    if( m_instance.getInstanceContentId() != 8 || m_instance.getState() != InstanceContentState::DutyInProgress ||
        !m_instance.isPlayerBound( player.getId() ) || player.getTerritoryId() != m_instance.getGuId() ||
        !player.isAlive() || !isCurrentObjective( "RunstopHeadgate" ) ||
        Common::Util::distance( player.getPos(), { 20.643f, 7.106f, 27.791f } ) > 7.f )
      return;

    if( m_instance.getDirectorVar( 0 ) & Ally )
      return;
    m_instance.setVar( 0, Ally );
    Network::Util::Packet::sendChat( player, Common::ChatType::SystemMessage, "You obtain a Runstop Headgate key." );
  }

  // r1r1 gimmick volumes 4297121..4297127. Their horizontal centres
  // differ from the crystal models. Use the floor height for movement.
  namespace
  {
    constexpr float veilRadius = 9.f;
    constexpr unsigned firstRoomLight = 3;
    constexpr const char* darkholdTerminals[] = {
      "MagitekterminalI", "MagitekterminalIII", "MagitekterminalIV", "MagitekterminalVIII", "MagitekterminalIX"
    };

    void setTerminal( Entity::EventObject& terminal, uint8_t state )
    {
      if( terminal.getState() == 18 )
        terminal.setState( 28 ); // Stop the pulse independently of the floor circle.
      // The create-object packet carries the animation for players entering range later.
      terminal.setAnimation( state );
      terminal.setState( state );
    }

    const Common::Vector3 crystalCenters[] = {
      { 36.031f, 8.079f, 207.278f }, { 112.013f, -3.877f, 176.042f }, { 139.627f, -10.727f, 108.323f },
      { 70.248f, -14.328f, 84.181f }, { 51.078f, -11.770f, 112.065f }, { 17.957f, -15.966f, 88.484f },
      { 20.050f, -10.955f, 49.631f }
    };

    void setCrystal( InstanceContent& area, unsigned index, bool lit )
    {
      auto object = area.getEObjByName( index ? "sgvf_r1r1_b0173_" + std::to_string( index ) : "sgvf_r1r1_b0173" );
      // vfbright_b_on / vfbright_b_off. The animation also goes to late joiners.
      object->setAnimation( lit ? 5 : 6 );
      object->setHidden( !lit );
    }
  }

  void Dungeon::initObjectives()
  {
    if( m_instance.getInstanceContentId() == 5 )
    {
      // The corridor packs use different templates and HP from Sow.
      auto plant = [&]( uint32_t layout, unsigned count, float offset, float radius ) {
        for( unsigned i = 0; i < count; ++i )
        {
          auto pod = m_instance.createBNpcFromLayoutIdNoPush( layout, 369, Common::Enemy );
          if( !pod )
            return;
          auto pos = pod->getPos();
          const auto angle = 6.2831853f * i / count;
          pos.x += radius * std::sin( angle );
          pos.z += offset + radius * std::cos( angle );
          if( auto nav = m_instance.getNaviProvider(); nav && nav->hasNaviMesh() )
          {
            const auto floor = nav->findNearestPosition( pos.x, pos.y, pos.z );
            if( Common::Util::distance( pos, floor ) < 5.f )
              pos = floor;
          }
          pod->setEncounterHp( 369 );
          pod->resetFlags( Entity::PassiveObject );
          pod->setPos( pos, false );
          m_instance.pushActor( pod );
          m_valePods.push_back( { pod, {} } );
        }
      };
      plant( 4249496, 4, 0.f, 3.f );
      plant( 4249497, 6, -13.f, 4.f );
      plant( 4249497, 3, -6.f, 2.f );
      plant( 4249497, 6, 1.f, 4.f );
      // Cleansing fruit are usable objects. Sow produces separate attackable NPCs.
      for( unsigned i = 0; i < m_fruit.size(); ++i )
      {
        const auto center = i < 8 ? Common::Vector3{ 27.51f, -9.26f, 2.82f } :
                                   Common::Vector3{ -411.46f, -33.3f, -126.85f };
        const auto angle = 6.2831853f * ( i % 8 ) / 8;
        Common::Vector3 pos{ center.x + 9.f * std::sin( angle ), center.y, center.z + 9.f * std::cos( angle ) };
        if( auto nav = m_instance.getNaviProvider(); nav && nav->hasNaviMesh() )
        {
          const auto floor = nav->findNearestPosition( pos.x, pos.y, pos.z );
          if( Common::Util::distance( pos, floor ) < 4.f )
            pos = floor;
        }
        auto& fruit = m_fruit[ i ];
        fruit.status = i < 8 ? 302 : 303;
        fruit.object = m_instance.addEObj( "MorbolFruit" + std::to_string( i ), 2000778, 0, 70000501 + i, 4, pos, 1.f, 0.f, 0 );
        fruit.object->setHidden( true );
      }
    }
    if( m_instance.getInstanceContentId() == 13 )
    {
      for( auto name : darkholdTerminals )
      {
        auto terminal = m_instance.getEObjByName( name );
        terminal->toggleNameHidden( true );
        terminal->setHideMask( 7 );
        setTerminal( *terminal, 3 ); // vf_tarmn1_on
      }
      for( auto name : { "CellGate", "Grandhallgate", "HoldGate" } )
      {
        auto gate = m_instance.getEObjByName( name );
        gate->toggleNameHidden( true );
        gate->setHideMask( 7 );
        gate->setBarrier( true );
      }
      m_instance.getEObjByName( "HoldGate" )->setAnimation( 1 ); // vf_baria_on
      for( unsigned i = 0; i < std::size( crystalCenters ); ++i )
      {
        setCrystal( m_instance, i, i <= firstRoomLight );
        m_instance.getEObjByName( i ? "sgvf_r1r1_b0173_" + std::to_string( i ) : "sgvf_r1r1_b0173" )->toggleNameHidden( true );
      }
    }
    if( m_instance.getInstanceContentId() == 8 )
    {
      for( const auto* name : { "RunstopHeadgate", "RunstopGutgate", "RunstopBackgate", "LongstopHeadgate", "LongstopGutgate" } )
      {
        auto gate = m_instance.getEObjByName( name );
        gate->setHideMask( 7 );
        gate->setBarrier( true );
      }
    }
    if( m_instance.getInstanceContentId() == 6 )
    {
      m_lampPhase = 0;
      m_lampDue.fill( 0 );
      for( auto name : Lamps )
        setLamp( *m_instance.getEObjByName( name ), false );
      for( int i = 0; i <= 6; ++i )
        m_instance.getEObjByName( i ? "Tinykey_" + std::to_string( i ) : "Tinykey" )->setHidden( false );
      // Layout 3633144 has no interaction handler in the 3.3 EObj sheet.
      for( int i = 0; i <= 7; ++i )
      {
        auto door = m_instance.getEObjByName( i ? "Lockeddoor_" + std::to_string( i ) : "Lockeddoor" );
      door->setBarrier( i != 3 );
      }
      m_instance.getEObjByName( "Sealedbarrier" )->setAnimation( 6 );
    }
    if( m_instance.getInstanceContentId() != 9 )
      return;

    for( const auto& relic : Relics )
    {
      auto door = m_instance.getEObjByName( relic.door );
      door->setBarrier( true );
      m_instance.getEObjByName( relic.name )->setHidden( false );
      m_instance.getEObjByName( relic.pedestal )->setHidden( false );
    }
    for( auto name : { "Sealeddoor_1", "Sealeddoor_2", "RewardDoor" } )
    {
      auto door = m_instance.getEObjByName( name );
      door->setBarrier( true );
    }
    for( auto name : Tiles )
      m_instance.getEObjByName( name )->setHidden( true );
    for( auto name : JurorPanels )
      m_instance.getEObjByName( name )->setHidden( true );
    for( auto name : Verges )
      m_instance.getEObjByName( name )->setHidden( true );
    for( auto name : { "Leftpan", "Rightpan" } )
      m_instance.getEObjByName( name )->setHidden( false );
    for( auto name : { "Leftpan_1", "Rightpan_1", "unknown_5", "unknown_6" } )
      m_instance.getEObjByName( name )->setHidden( true );
  }

  void Dungeon::applyDoom( Entity::CharaPtr source, Entity::CharaPtr target )
  {
    const auto content = m_instance.getInstanceContentId();
    if( ( content != 9 && content != 30 ) || !source || !target || !target->isPlayer() ||
        !target->isAlive() || target->getTerritoryId() != m_instance.getGuId() )
      return;
    if( content == 30 )
    {
      if( target->hasStatusEffect( Doom ) || m_doomDeadline )
        return;
      m_doomDeadline = m_tickCount + 10000;
      // Keep the icon through the last server tick so we can resolve death or cleansing once.
      target->addStatusEffect( StatusEffect::make_StatusEffect( Doom, source, target, 11000, 3000 ) );
      m_doomed.push_back( target );
      return;
    }
    if( !m_doomDeadline )
    {
      m_doomDeadline = m_tickCount + 12000;
      auto tile = m_instance.getEObjByName( Tiles[ m_tile ] );
      tile->setHidden( false );
      tile->setState( 5 );
      m_partyDestination = tile->getPos();
    }
    if( target->hasStatusEffect( Doom ) )
      return;
    // Keep the icon through the last server tick so we can resolve death or cleansing once.
    target->addStatusEffect( StatusEffect::make_StatusEffect( Doom, source, target, 13000, 3000 ) );
    m_doomed.push_back( target );
  }

  void Dungeon::updateDoom( uint64_t now )
  {
    if( m_instance.getInstanceContentId() == 30 )
    {
      auto fight = m_instance.getEncounter( "ManxomeMolaaJaJa" );
      const bool active = fight && fight->getStatus() == Encounter::EncounterStatus::ACTIVE;
      bool partyAlive = false;
      for( const auto& [ id, player ] : m_instance.getPlayers() )
      {
        if( player && player->isAlive() && player->getTerritoryId() == m_instance.getGuId() )
        {
          partyAlive = true;
          break;
        }
      }
      for( auto it = m_doomed.begin(); it != m_doomed.end(); )
      {
        auto target = it->lock();
        if( target && target->hasStatusEffect( Doom ) )
        {
          const bool cleanse = !active || !partyAlive || !target->isAlive() ||
                               target->getTerritoryId() != m_instance.getGuId() ||
                               target->getHp() >= target->getMaxHp();
          if( !cleanse && now < m_doomDeadline )
          {
            ++it;
            continue;
          }
          target->removeSingleStatusEffectById( Doom );
          if( !cleanse )
            target->die();
        }
        it = m_doomed.erase( it );
      }
      if( m_doomed.empty() )
        m_doomDeadline = 0;
      return;
    }
    auto tile = m_instance.getEObjByName( Tiles[ m_tile ] );
    auto fight = m_instance.getEncounter( "Teratotaur" );
    const bool active = fight && fight->getStatus() == Encounter::EncounterStatus::ACTIVE;
    for( auto it = m_doomed.begin(); it != m_doomed.end(); )
    {
      auto target = it->lock();
      if( target && target->hasStatusEffect( Doom ) )
      {
        const bool cleanse = !active || !target->isAlive() || target->getTerritoryId() != m_instance.getGuId() ||
                             onPanel( target->getPos(), tile->getPos() );
        if( !cleanse && now < m_doomDeadline )
        {
          ++it;
          continue;
        }
        target->removeSingleStatusEffectById( Doom );
        if( !cleanse )
          target->die();
      }
      it = m_doomed.erase( it );
    }
    if( m_doomed.empty() )
    {
      tile->setHidden( true );
      m_tile = ( m_tile + 1 ) % Tiles.size();
      m_doomDeadline = 0;
      m_partyDestination.reset();
    }
  }

  void Dungeon::updateCamio( uint64_t now )
  {
    auto fight = m_instance.getEncounter( "Camio" );
    if( fight->getStatus() != Encounter::EncounterStatus::ACTIVE )
    {
      m_camioRaise = 0;
      return;
    }
    constexpr uint32_t demons[]{ 4265634, 4265636, 4265638, 4265639, 4265640 };
    std::vector< uint32_t > dead;
    Entity::CharaPtr target;
    for( auto layout : demons )
    {
      auto demon = fight->getBNpc( layout );
      if( !demon || !demon->isAlive() )
        dead.push_back( layout );
      else if( !target )
        target = demon->hateListGetHighest();
    }
    if( dead.empty() || dead.size() == std::size( demons ) )
      m_camioRaise = 0;
    else if( !m_camioRaise )
    {
      m_camioRaise = now + 25000;
      for( const auto& [ id, player ] : m_instance.getPlayers() )
        Network::Util::Packet::sendChat( *player, Common::ChatType::SystemMessage,
                                       "Defeat the remaining camios within 25 seconds to prevent their revival!" );
    }
    else if( target && now >= m_camioRaise )
    {
      for( auto layout : dead )
        if( auto raised = fight->spawnParticipant( layout, 0, 0, 0, nullptr, 0.f, target ) )
          raised->setHp( raised->getMaxHp() / 2 );
      m_camioRaise = 0;
    }
  }

  void Dungeon::updateGiants()
  {
    auto fight = m_instance.getEncounter( "Giants" );
    if( fight->getStatus() != Encounter::EncounterStatus::ACTIVE )
      return;
    std::vector< Entity::BNpcPtr > relics;
    for( auto layout : { 4269779, 4269780, 4269781 } )
      if( auto relic = fight->getBNpc( layout ); relic && relic->isAlive() )
        relics.push_back( relic );
    if( relics.empty() )
    {
      fight->reset();
      return;
    }
    // Two points put the nearest relic above a sight pull. A single
    // ordinary attack can peel the giant away from the artifact.
    for( const auto& [ id, npc ] : m_instance.getBNpcs() )
    {
      if( !npc->isAlive() || !npc->getEnemyType() || npc->hateListGetHighestValue() > 1 ||
          fight->getBNpc( npc->getLayoutId() ) != npc )
        continue;
      auto relic = *std::min_element( relics.begin(), relics.end(), [&]( const auto& a, const auto& b ) {
        return Common::Util::distance( npc->getPos(), a->getPos() ) < Common::Util::distance( npc->getPos(), b->getPos() );
      } );
      npc->hateListAdd( relic, 2 );
      npc->aggro( relic );
    }
  }

  void Dungeon::updateQarn( const std::string& key, uint64_t now )
  {
    auto fight = m_instance.getEncounter( key );
    if( key == "Teratotaur" )
    {
      // The HP wave supplies the first pair. Later pairs follow a timer.
      auto boss = fight->getBNpc( 4002742 );
      if( fight->getStatus() != Encounter::EncounterStatus::ACTIVE || !boss || !boss->isAlive() ||
          !fight->getBNpc( 4002746 ) )
        m_nextWespes = 0;
      else if( !m_nextWespes )
        m_nextWespes = now + 45000;
      else if( now >= m_nextWespes )
      {
        if( auto target = boss->hateListGetHighest() )
        {
          for( auto layout : { 4002746u, 70000901u } )
            fight->spawnParticipant( layout, 0, 0, 0, nullptr, 0.f, target );
          m_nextWespes = now + 45000;
        }
      }
      return;
    }
    for( const auto& plate : Plates )
    {
      if( key != plate.fight )
        continue;
      auto head = fight->getBNpc( plate.head );
      auto panel = m_instance.getEObjByName( plate.panel );
      if( !head )
        return;
      // Check overlap with the head's hitbox, not only its centre.
      const bool aligned = onPanel( head->getPos(), panel->getPos(), 3.f + head->getRadius() );
      if( !head->isAlive() )
      {
        if( !aligned )
        {
          fight->reset();
          panel->setHidden( false );
          return;
        }
        panel->setHidden( true );
        if( plate.sideDoor )
          openGate( plate.sideDoor );
      }
      else
      {
        if( aligned != !!panel->getPermissionInvisibility() )
          panel->setHidden( aligned );
        if( auto target = head->hateListGetHighest(); target &&
            Common::Util::distance( target->getPos(), panel->getPos() ) < 25.f )
          m_partyDestination = panel->getPos();
        else if( m_partyDestination && onPanel( *m_partyDestination, panel->getPos() ) )
          m_partyDestination.reset();
      }
      return;
    }

    if( key == "Adjudicator" )
    {
      auto juror = fight->getBNpc( 4003480 );
      if( juror && !juror->isAlive() )
      {
        bool sealed = false;
        for( auto name : JurorPanels )
          sealed |= onPanel( juror->getPos(), m_instance.getEObjByName( name )->getPos(), 3.f + juror->getRadius() );
        if( !sealed )
          juror = fight->spawnParticipant( 4003480 );
      }
      for( auto name : JurorPanels )
      {
        auto panel = m_instance.getEObjByName( name );
        const bool active = juror && juror->isAlive();
        if( active == !!panel->getPermissionInvisibility() )
          panel->setHidden( !active );
      }
      if( juror && juror->isAlive() )
        m_partyDestination = m_instance.getEObjByName( "JurorSouth" )->getPos();
      else
        m_partyDestination.reset();

      constexpr uint32_t layouts[]{ 4323645, 4323648, 4323653, 4323654 };
      for( size_t i = 0; i < Verges.size(); ++i )
      {
        auto npc = fight->getBNpc( layouts[ i ] );
        auto field = m_instance.getEObjByName( Verges[ i ] );
        const bool active = npc && npc->isAlive();
        if( active == !!field->getPermissionInvisibility() )
        {
          field->setHidden( !active );
          if( active )
            field->setState( 5 );
        }
      }
    }
  }

  bool Dungeon::interactObjective( Entity::Player& player, Entity::EventObject& object )
  {
    const auto& name = object.getName();
    const auto content = m_instance.getInstanceContentId();
    // Only standing in a circle can complete it. A Talk packet can arrive from seven yalms away.
    if( content == 13 && name.find( "Magitekterminal" ) == 0 )
      return true;
    if( content == 8 )
    {
      if( !isCurrentObjective( name ) )
        return true;
      if( name == "RunstopHeadgate" && !( m_instance.getDirectorVar( 0 ) & Ally ) )
      {
        Network::Util::Packet::sendChat( player, Common::ChatType::SystemMessage, "You need the Runstop Headgate key from the Goblin Pathfinder." );
        return true;
      }
      object.setState( eDoorState::Open );
      return false;
    }
    if( content == 10010 && std::find( BlueFlames.begin(), BlueFlames.end(), name ) != BlueFlames.end() )
    {
      object.setHidden( true );
      updateBlueFlames();
      return true;
    }
    if( content == 6 )
    {
      if( name.find( "Voidlamp" ) == 0 )
      {
        extinguishLamp( player, object );
        return true;
      }
      const auto keys = m_instance.getDirectorVar( TinyKeys );
      if( name.find( "Tinykey" ) == 0 )
      {
        if( !m_completed.insert( name ).second )
          return true;
        object.setHidden( true );
        m_instance.setVar( TinyKeys, keys + 1 );
        Network::Util::Packet::sendChat( player, Common::ChatType::SystemMessage, "You obtain a tiny key." );
        return true;
      }
      if( name.find( "Lockeddoor" ) == 0 )
      {
        if( !keys )
          Network::Util::Packet::sendChat( player, Common::ChatType::SystemMessage, "You need a tiny key to unlock this door." );
        else if( !m_completed.count( name ) )
        {
          m_instance.setVar( TinyKeys, keys - 1 );
          openGate( name );
        }
        return true;
      }
      if( isCurrentObjective( name ) )
      {
        const auto flags = m_instance.getDirectorVar( ManorObjectives );
        if( name == "Greenkey" )
          m_instance.setVar( ManorObjectives, flags | GreenKey );
        else if( name == "Yellowkey" )
          m_instance.setVar( ManorObjectives, flags | YellowKey );
        else if( name == "Bloodyparchment" )
          m_instance.setVar( ManorObjectives, flags | BloodyParchment );
        else if( name == "Sealedbarrier" )
          object.setAnimation( 3 );
      }
      else
      {
        const char* hint = name == "IvyDoor" ? "You need the green key." :
                           name == "CarnationDoor" ? "You need the yellow key." :
                           name == "Sealedbarrier" ? "You need the bloody parchment." : nullptr;
        if( hint )
          Network::Util::Packet::sendChat( player, Common::ChatType::SystemMessage, hint );
      }
    }
    if( content == 9 )
    {
      for( const auto& relic : Relics )
      {
        if( name == relic.name )
        {
          if( ( name == "TheFlameofMagic" && !m_completed.count( "Sealeddoor_2" ) ) ||
              ( name == "TheFruitofKnowledge" && !m_completed.count( "Sealeddoor_1" ) ) )
            return true;
          m_completed.insert( name );
          object.setHidden( true );
          return true;
        }
        if( name == relic.pedestal )
        {
          if( m_completed.count( relic.name ) )
          {
            object.setHidden( true );
            openGate( relic.door );
          }
          return true;
        }
      }
      if( name == "Leftpan" || name == "Rightpan" )
      {
        if( m_completed.count( name == "Leftpan" ? "TheFlameofMagic" : "TheFruitofKnowledge" ) )
        {
          m_completed.insert( name );
          object.setHidden( true );
          m_instance.getEObjByName( name + "_1" )->setHidden( false );
        }
        return true;
      }
      if( name == "TheScalesofJudgment" && m_completed.count( "Leftpan" ) && m_completed.count( "Rightpan" ) &&
          !m_steps[ m_step ].objects.empty() )
        openGate( "RewardDoor" );
      return false;
    }
    if( content == 10004 && name == "Herbpatch" )
    {
      auto fight = m_instance.getEncounter( "GilTurtle" );
      auto turtle = fight->getBNpc( 3538835 );
      auto sprite = fight->getBNpc( 4098240 );
      if( turtle && turtle->isAlive() && turtle->getHpPercent() <= 25 && sprite && !sprite->isAlive() &&
          onPanel( turtle->getPos(), object.getPos(), 12.f ) )
      {
        for( uint32_t layout = 3538837; layout <= 3538842; ++layout )
          if( auto raider = fight->getBNpc( layout ); raider && raider->isAlive() )
            return true;
        object.setHidden( true );
        fight->setStatus( Encounter::EncounterStatus::SUCCESS );
        fight->removeBNpcs( true );
      }
      return true;
    }
    return false;
  }

  Entity::EventObjectPtr Dungeon::nearestLamp( const Common::Vector3& from ) const
  {
    Entity::EventObjectPtr result;
    if( !m_lampPhase )
      return result;
    for( auto name : Lamps )
    {
      auto lamp = m_instance.getEObjByName( name );
      if( !lamp->getPermissionInvisibility() &&
          ( !result || Common::Util::distance( from, lamp->getPos() ) < Common::Util::distance( from, result->getPos() ) ) )
        result = lamp;
    }
    return result;
  }

  bool Dungeon::extinguishLamp( Entity::Player& player, Entity::EventObject& lamp )
  {
    if( !m_lampPhase || lamp.getPermissionInvisibility() || !player.isAlive() ||
        player.getTerritoryId() != m_instance.getGuId() || Common::Util::distance( player.getPos(), lamp.getPos() ) > 7.f ||
        std::find( Lamps.begin(), Lamps.end(), lamp.getName() ) == Lamps.end() )
      return false;
    setLamp( lamp, false );
    return true;
  }

  void Dungeon::updateAmandine( uint64_t now )
  {
    auto fight = m_instance.getEncounter( "Amandine" );
    if( fight->getStatus() == Encounter::EncounterStatus::SUCCESS )
      m_instance.setVar( ManorObjectives, m_instance.getDirectorVar( ManorObjectives ) | Amandine );
    auto boss = fight->getBNpc( 3632938 );
    if( !boss || !boss->isAlive() || fight->getStatus() != Encounter::EncounterStatus::ACTIVE )
    {
      if( m_lampPhase )
        for( auto name : Lamps )
          setLamp( *m_instance.getEObjByName( name ), false );
      m_lampPhase = 0;
      m_lampDue.fill( 0 );
      m_amandineStart.reset();
      m_amandineSpawns = 0;
      return;
    }
    if( !m_amandineStart )
      m_amandineStart = now;
    const auto elapsed = now >= *m_amandineStart ? now - *m_amandineStart : 0;
    if( m_amandineSpawns == 0 && elapsed >= 40000 &&
        fight->spawnParticipant( 3632946, 0, 0, 0, nullptr, 0.f, boss->hateListGetHighest() ) )
      ++m_amandineSpawns;
    if( m_amandineSpawns == 1 && elapsed >= 60000 &&
        fight->spawnParticipant( 3632947, 0, 0, 0, nullptr, 0.f, boss->hateListGetHighest() ) )
      ++m_amandineSpawns;
    // The four invisible lamp casters share the positions of Voidlamp, _1, _2 and _3.
    static constexpr uint32_t lampLayouts[] = { 3760036, 3759943, 3759978, 3759975 };
    const auto phase = boss->getHpPercent() <= 50 ? 2 : boss->getHpPercent() <= 75 ? 1 : 0;
    if( phase > m_lampPhase )
    {
      m_lampPhase = phase;
      for( size_t i = 0; i < Lamps.size(); ++i )
      {
        auto lamp = m_instance.getEObjByName( Lamps[ i ] );
        if( lamp->getPermissionInvisibility() )
        {
          if( !fight->getBNpc( lampLayouts[ i ] ) && !fight->spawnParticipant( lampLayouts[ i ] ) )
            continue;
          setLamp( *lamp, true );
          m_lampDue[ i ] = now + 3000;
        }
      }
    }
    if( !m_lampPhase )
      return;
    uint32_t due = 0;
    for( size_t i = 0; i < Lamps.size(); ++i )
    {
      auto lamp = m_instance.getEObjByName( Lamps[ i ] );
      if( lamp->getPermissionInvisibility() )
      {
        m_lampDue[ i ] = 0;
        continue;
      }
      if( !m_lampDue[ i ] || now < m_lampDue[ i ] )
        continue;
      if( auto caster = fight->getBNpc( lampLayouts[ i ] ) )
      {
        playScriptedAction( m_instance, caster, 707, caster );
        ++due;
      }
      m_lampDue[ i ] = now + 10000;
    }
    if( due )
      for( const auto& target : dungeonParty( m_instance ) )
        if( auto member = target->getAsPlayer(); member && member->isAlive() && onPanel( member->getPos(), { -2, 17, 4 }, 35.f ) )
          member->takeDamage( due * 30 );
  }

  void Dungeon::updatePathfinders()
  {
    // The village ambushes use dormant layouts. The first pair of Comet
    // Chasers already patrols the path and must never be spawned twice.
    struct Ambush
    {
      uint32_t coffer;
      uint32_t goblin;
      std::array< uint32_t, 3 > attackers;
    };
    static constexpr Ambush camps[] = {
      { 4002563, 4155136, { 3992769, 3977691, 3977692 } },
      { 4002566, 4000410, { 3977704, 3977705 } },
      { 4002572, 4000412, { 3977696, 3977697, 3977698 } },
      { 4002576, 4000414, { 3977699, 3977700, 3977701 } }
    };
    for( const auto& camp : camps )
    {
      auto coffer = std::find_if( m_treasure.begin(), m_treasure.end(),
        [&]( const auto& chest ) { return chest.layoutId == camp.coffer; } );
      if( coffer == m_treasure.end() || coffer->id )
        continue;

      auto it = m_rescues.find( camp.coffer );
      if( it == m_rescues.end() )
      {
        const auto& players = m_instance.getPlayers();
        if( std::none_of( players.begin(), players.end(), [&]( const auto& entry ) {
              return entry.second->isAlive() && Common::Util::distance( entry.second->getPos(), coffer->position ) < 19.f;
            } ) )
          continue;

        it = m_rescues.try_emplace( camp.coffer ).first;
        auto& rescue = it->second;
        auto goblin = m_instance.createBNpcFromLayoutIdNoPush( camp.goblin, 1750, Common::BNpcType::Friendly );
        if( !goblin )
          continue;
        goblin->setFlag( Entity::NoRoam | Entity::AutoAttackDisabled );
        m_instance.pushActor( goblin );
        rescue.pathfinder = goblin;
        goblinYell( m_instance, *goblin, 143 );
        for( auto layout : camp.attackers )
        {
          if( !layout )
            continue;
          auto mob = m_instance.getActiveBNpcByLayoutId( layout );
          if( !mob && layout != 3977691 && layout != 3977692 )
            mob = m_instance.createBNpcFromLayoutId( layout, 1250, Common::BNpcType::Enemy );
          if( !mob || !mob->isAlive() )
            continue;
          rescue.attackers.push_back( mob );
          if( !mob->hateListGetHighest() )
            mob->aggro( goblin );
        }
      }

      auto& rescue = it->second;
      auto goblin = rescue.pathfinder;
      if( !goblin )
        continue;
      if( !goblin->isAlive() )
      {
        // A failed rescue costs only its coffer and cannot be farmed by re-entry.
        rescue = {};
        continue;
      }
      if( !rescue.warned && goblin->getHpPercent() <= 25 )
      {
        goblinYell( m_instance, *goblin, 144 );
        rescue.warned = true;
      }
      if( std::any_of( rescue.attackers.begin(), rescue.attackers.end(),
                       []( const auto& mob ) { return mob->isAlive(); } ) )
        continue;
      goblinYell( m_instance, *goblin, 147 );
      m_completed.insert( coffer->objective );
      rescue = {};
    }
  }

  void Dungeon::updateBrayflox( const std::string& key, uint64_t now )
  {
    auto fight = m_instance.getEncounter( key );
    const bool active = fight->getStatus() == Encounter::EncounterStatus::ACTIVE;
    const bool cleared = fight->getStatus() == Encounter::EncounterStatus::SUCCESS;
    const auto mark = [&]( uint8_t bits ) {
      const auto flags = m_instance.getDirectorVar( 0 );
      if( ( flags & bits ) != bits )
        m_instance.setVar( 0, flags | bits );
    };

    if( key == "Pelican" )
    {
      if( cleared )
        mark( Runstop );
      if( !active )
      {
        m_nextWhistle = 0;
        return;
      }

      auto boss = fight->getBNpc( 3992765 );
      if( !m_nextWhistle )
        m_nextWhistle = now + 60000;
      if( !boss || !boss->isAlive() || now < m_nextWhistle || boss->getCurrentAction() )
        return;
      auto target = boss->hateListGetHighest();
      if( !target )
        return;
      playScriptedAction( m_instance, boss, 983, boss );
      m_nextWhistle = now + 60000;
      // Opening Violet Backs occupy the two slots used by Blue and Sable on later calls.
      for( auto layout : { 4102260u, 4102269u, 4102276u } )
      {
        const auto opening = layout == 4102260 ? 3992822u : layout == 4102276 ? 4127147u : 0u;
        auto violet = fight->getBNpc( opening );
        if( violet && violet->isAlive() )
          continue;
        auto bird = fight->getBNpc( layout );
        if( !bird || !bird->isAlive() )
          fight->spawnParticipant( layout, 0, 0, 0, nullptr, 0.f, target );
      }
    }
    else if( key == "InfernoDrake" )
    {
      if( cleared )
        mark( Mudstop );
      if( !active )
      {
        m_nextBangToss = m_bangTossEnd = 0;
        return;
      }

      auto boss = fight->getBNpc( 4102301 );
      if( !boss || !boss->isAlive() || !fight->getBNpc( 4102303 ) )
        return;
      auto helper = fight->getBNpc( 4102292 );
      if( !helper )
      {
        helper = fight->spawnParticipant( 4102292 );
        if( !helper )
          return;
        goblinYell( m_instance, *helper, 151 );
        m_nextBangToss = now + 3000;
      }
      if( m_bangTossEnd && now >= m_bangTossEnd )
      {
        boss->hateListRemove( helper );
        m_bangTossEnd = 0;
      }
      if( now < m_nextBangToss || boss->getCurrentAction() )
        return;
      const auto tank = boss->hateListGetHighest();
      if( !tank )
        return;
      helper->face( boss->getPos() );
      helper->sendPositionUpdate( now );
      playScriptedAction( m_instance, helper, 990, boss );
      if( !boss->hasStatusEffect( 197 ) )
        boss->addStatusEffect( StatusEffect::make_StatusEffect( 197, boss, boss, 15000, 3000 ) );
      goblinYell( m_instance, *helper, 156 );
      boss->hateListAdd( helper, boss->hateListGetHighestValue() + 1 );
      m_bangTossEnd = now + 5000;
      m_nextBangToss = now + 21000;
      for( const auto& member : dungeonParty( m_instance ) )
      {
        auto player = member->getAsPlayer();
        if( !player || !player->isAlive() || player == tank ||
            Common::Util::distance( boss->getPos(), player->getPos() ) > 20.f )
          continue;
        if( auto controller = helper->getController() )
          controller->pathTo( player->getPos(), 1.f, AI::Controller::Controller::PathFlags::PreserveCombat );
        break;
      }
    }
    else if( key == "Hellbender" )
    {
      // The first dragon is part of this encounter. Touchdown finishes the
      // eft, then the party drives off Aiatar before the exit can unlock.
      auto dragon = fight->getBNpc( 3977798 );
      auto eft = fight->getBNpc( 3997806 );
      if( active && dragon && eft && eft->isAlive() )
        eft->takeDamage( eft->getHp(), false );
      if( cleared && dragon && dragon->isAlive() )
      {
        playScriptedAction( m_instance, dragon, 565, dragon );
        fight->removeBNpcs( true );
      }
    }
    else if( key == "Aiatar" )
    {
      // Event range 4105944 spans the entrance to Dragonsleep. Also handle
      // a player who crosses the thin trigger between two territory ticks.
      if( !( m_instance.getDirectorVar( 0 ) & Heart ) )
      {
        if( active || cleared )
          mark( Heart );
        else
          for( const auto& [ id, player ] : m_instance.getPlayers() )
            if( Common::Util::distance( player->getPos(), fight->getArenaCenter() ) <= 31.f )
            {
              mark( Heart );
              break;
            }
      }
      if( cleared )
        mark( Aiatar );
      updateAiatar( now );
    }
  }

  void Dungeon::updateAiatar( uint64_t now )
  {
    auto fight = m_instance.getEncounter( "Aiatar" );
    auto boss = fight->getBNpc( 3977791 );
    const bool active = boss && boss->isAlive() && fight->getStatus() == Encounter::EncounterStatus::ACTIVE;
    while( !m_toxicPools.empty() && ( !active || now >= m_toxicPools.front().expires ) )
    {
      m_instance.removeActor( m_toxicPools.front().actor );
      m_toxicPools.pop_front();
    }
    if( !active )
    {
      m_vomit.reset();
      m_toxicPulse = 0;
      return;
    }
    auto cast = boss->getCurrentAction();
    if( m_vomit && cast != m_vomit && !m_vomit->isInterrupted() && !m_vomit->getCastTimeRest() )
    {
      auto victim = boss->lookupTargetById( m_vomit->getTargetId() );
      if( victim && victim->isPlayer() && victim->getTerritoryId() == m_instance.getGuId() )
      {
        auto pool = std::make_shared< Entity::AreaObject >( m_instance.getNextActorId(), 563, 45, 196,
                                                           6.f, boss, victim->getPos() );
        m_instance.pushActor( pool );
        m_toxicPools.push_back( { pool, now + 45000 } );
      }
    }
    m_vomit = cast && cast->getId() == 563 ? cast : nullptr;
    if( m_toxicPools.empty() || now < m_toxicPulse )
      return;
    m_toxicPulse = now + 3000;
    auto inside = [&]( const auto& actor ) {
      return std::any_of( m_toxicPools.begin(), m_toxicPools.end(), [&]( const auto& pool ) {
        return onPanel( actor->getPos(), pool.actor->getPos(), 6.f );
      } );
    };
    if( inside( boss ) )
      boss->heal( boss->getMaxHp() / 50 );
    for( const auto& target : dungeonParty( m_instance ) )
    {
      auto player = target->getAsPlayer();
      if( !player || !player->isAlive() || !inside( player ) || player->hasStatusEffect( 18 ) )
        continue;
      auto poison = StatusEffect::make_StatusEffect( 18, boss, player, 6500, 3000 );
      poison->registerTickEffect( Common::ParamModifier::TickDamage, 45 );
      player->addStatusEffect( poison );
    }
  }

  void Dungeon::updateTunnelWorm( uint64_t now )
  {
    using Phase = WormBurrow::Phase;
    auto fight = m_instance.getEncounter( "GiantTunnelWorm" );
    auto boss = fight->getBNpc( 4090078 );
    auto pillar = fight->getBNpc( 4272320 );
    auto desert = fight->getBNpc( 4272319 );
    auto& worm = m_worm;
    if( !boss || !boss->isAlive() || !pillar || !desert || fight->getStatus() != Encounter::EncounterStatus::ACTIVE )
    {
      worm = {};
      return;
    }
    if( worm.bossId != boss->getId() )
    {
      worm = {};
      worm.bossId = boss->getId();
      // The first Earthbreak lands around 39s, 11.5s after the dive starts.
      worm.due = now + 27200;
    }
    if( now < worm.due )
      return;

    const auto center = boss->getSpawnPos();
    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    auto partyPoint = [ & ] {
      std::vector< Common::Vector3 > points;
      for( const auto& actor : dungeonParty( m_instance ) )
        if( auto player = actor->getAsPlayer(); player && player->isAlive() && fight->isPositionInside( player->getPos() ) )
          points.push_back( player->getPos() );
      if( points.empty() )
        return center;
      auto& rng = Common::Service< Common::Random::RNGMgr >::ref();
      return points[ rng.getRandGenerator< int >( 0, static_cast< int >( points.size() ) - 1 ).next() ];
    };
    auto floorPoint = [ & ]( Common::Vector3 pos ) {
      pos.y = center.y;
      if( auto nav = m_instance.getNaviProvider(); nav && nav->hasNaviMesh() )
      {
        const auto floor = nav->findNearestPosition( pos.x, pos.y, pos.z );
        if( Common::Util::distance( pos, floor ) < 3.f )
          return floor;
      }
      return pos;
    };
    auto move = [ now ]( const Entity::BNpcPtr& actor, const Common::Vector3& pos ) {
      actor->setPos( pos );
      actor->sendPositionUpdate( now );
    };
    auto play = []( const Entity::BNpcPtr& actor, uint32_t timeline ) {
      Network::Util::Packet::sendActorControl( actor->getInRangePlayerIds(), actor->getId(),
                                               Network::ActorControl::PlayCharacterActionTimeline, timeline );
    };

    switch( worm.phase )
    {
      case Phase::Ground:
        if( !boss->hateListGetHighest() || boss->getCurrentAction() || boss->isFacingLocked() )
          return;
        // The 3.3 warp-start timeline hides the model. Earthbreak's warp-end
        // reveals the same actor, preserving its enmity through the dive.
        play( boss, 1269 );
        worm.addedFlags = ( Entity::Immobile | Entity::TurningDisabled | Entity::AutoAttackDisabled |
                            Entity::Untargetable ) & ~boss->getFlags();
        boss->setFlag( worm.addedFlags );
        boss->setInvincibilityType( Common::InvincibilityIgnoreDamage );
        worm.struck.clear();
        worm.step = 0;
        if( worm.vortex )
          move( desert, center );
        worm.phase = worm.vortex ? Phase::Vortex : Phase::Charge;
        worm.due = now + ( worm.vortex ? 5500 : 8000 );
        if( !m_instance.getPlayers().empty() )
          m_instance.sendEventLogMessage( *m_instance.getPlayers().begin()->second, m_instance, 2095 );
        break;

      case Phase::Charge:
      {
        // Aim once. The helper emits overlapping four-yalm eruptions,
        // but crossing a single trail should only hit a player once.
        if( worm.step == 0 )
        {
          const auto offset = partyPoint() - center;
          const float angle = std::hypot( offset.x, offset.z ) > 0.1f ? std::atan2( offset.x, offset.z ) : boss->getRot();
          worm.direction = { std::sin( angle ), 0.f, std::cos( angle ) };
        }
        const auto pos = floorPoint( center + worm.direction * ( 6.f * worm.step - 18.f ) );
        move( boss, pos );
        move( pillar, pos );
        worm.pillar = pos;
        struct FreshTarget final : Util::ActorFilter {
          explicit FreshTarget( const std::set< uint32_t >& struck ) : hits( struck ) {}
          const std::set< uint32_t >& hits;
          bool conditionApplies( Entity::GameObject& actor ) override { return !hits.count( actor.getId() ); }
        };
        auto pulse = Action::make_Action( pillar, 1113, 0 );
        pulse->setTargetId( pillar->getId() );
        pulse->setPos( pos );
        if( pulse->init( 360 ) )
        {
          pulse->addActorFilter( std::make_shared< FreshTarget >( worm.struck ) );
          pulse->start();
          for( const auto& hit : pulse->getHitCharas() )
            worm.struck.insert( hit->getId() );
        }
        // Give a player at the marker three seconds to run out of the
        // 14.5-yalm blast. The seven pulses and impact time stay fixed.
        if( ++worm.step == 2 )
        {
          auto offset = partyPoint() - center;
          const float distance = std::hypot( offset.x, offset.z );
          if( distance > 18.f )
            offset = offset * ( 18.f / distance );
          worm.breach = floorPoint( center + offset );
          move( desert, *worm.breach );
          play( desert, 2317 );
        }
        if( worm.step == 7 )
          worm.phase = Phase::Breach;
        worm.due = now + 500;
        break;
      }
      case Phase::Vortex:
        move( boss, center );
        play( desert, 1286 );
        worm.phase = Phase::Pull;
        worm.due = now + 1500;
        break;

      case Phase::Pull:
        actions.handleTargetedAction( *desert, 1112, desert->getId(), 0 );
        worm.breach = center;
        worm.phase = Phase::Return;
        worm.due = now + 1700;
        break;

      case Phase::Return:
      {
        move( pillar, *worm.breach );
        play( pillar, 2317 );
        worm.phase = Phase::Breach;
        worm.due = now + 2300;
        break;
      }
      case Phase::Breach:
        worm.pillar.reset();
        move( boss, *worm.breach );
        if( !actions.handleTargetedAction( *boss, 531, boss->getId(), 0, 550 ) )
          play( boss, 1267 );
        worm.breach.reset();
        worm.phase = Phase::Recovery;
        worm.due = now + 1000;
        break;

      case Phase::Recovery:
        boss->removeFlag( worm.addedFlags );
        boss->setInvincibilityType( Common::InvincibilityNone );
        worm.vortex = !worm.vortex;
        worm.phase = Phase::Ground;
        worm.due = now + ( worm.vortex ? 32000 : 30000 );
        break;
    }
  }

  void Dungeon::updateTioman( uint64_t now )
  {
    auto fight = m_instance.getEncounter( "Tioman" );
    if( !fight )
      return;
    auto boss = fight->getBNpc( 70003742 );
    auto helper = fight->getBNpc( 5778003 );
    auto& phase = m_tioman;
    const bool active = boss && helper && boss->isAlive() && fight->getStatus() == Encounter::EncounterStatus::ACTIVE;
    auto marker = [&]( uint32_t id, uint32_t icon ) {
      for( const auto& [ key, player ] : m_instance.getPlayers() )
        Network::Util::Packet::sendActorControl( *player, id, icon ? Network::ActorControl::CombatIndicationShow : 0x24, icon );
    };
    auto clearMeteors = [&] {
      for( auto id : phase.meteors )
        marker( id, 0 );
      phase.meteors.clear();
    };
    if( !active || phase.bossId != boss->getId() )
    {
      clearMeteors();
      phase = {};
      if( !active )
        return;
      phase.bossId = boss->getId();
      phase.due = now + 4500;
    }

    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    auto& rng = Common::Service< Common::Random::RNGMgr >::ref();
    std::vector< Entity::PlayerPtr > party;
    for( const auto& actor : dungeonParty( m_instance ) )
      if( auto player = actor->getAsPlayer(); player && player->isAlive() && fight->isPositionInside( player->getPos() ) )
        party.push_back( player );
    if( party.empty() )
      return;
    auto randomTarget = [&] {
      return party[ rng.getRandGenerator< int >( 0, static_cast< int >( party.size() ) - 1 ).next() ];
    };
    auto impact = [&]( uint32_t action, const Common::Vector3& pos, uint16_t potency, float rot = 0.f ) {
      for( const auto& slot : helper->getSubActors() )
      {
        if( slot.pAction )
          continue;
        auto emitter = helper->getSubActor( slot.name );
        emitter->pos = pos;
        emitter->rot = rot;
        const auto self = action == 3819 || action == 4999;
        actions.handleSubActorAction( *helper, *emitter, action, self ? helper->getId() : 0, pos, potency );
        return;
      }
    };
    auto point = []( Common::Vector3 pos, float angle, float distance ) {
      pos.x += distance * std::sin( angle );
      pos.z += distance * std::cos( angle );
      return pos;
    };
    constexpr float eighth = 0.78539816f;
    const auto& parts = boss->getPartStates();
    const auto visible = static_cast< uint8_t >( Entity::BNpc::PartState::Visible );
    const bool wings = parts[ 0 ] == visible || parts[ 1 ] == visible;
    if( wings && !phase.wings )
    {
      if( auto current = boss->getCurrentAction() )
      {
        current->interrupt();
        boss->setCurrentAction( nullptr );
      }
      clearMeteors();
      phase = {};
      phase.bossId = boss->getId();
      phase.wings = true;
      phase.due = now;
      actions.handleTargetedAction( *boss, 3815, boss->getId(), 0 );
      Network::Util::Packet::sendActorControl( boss->getInRangePlayerIds(), boss->getId(), 0x1F, 89 );
    }
    else if( !wings && phase.wings )
    {
      Network::Util::Packet::sendActorControl( boss->getInRangePlayerIds(), boss->getId(), 0x1F, 0 );
      phase.wings = false;
      phase.finalPhase = true;
      phase.due = now + 4500;
    }

    // A marked volley can still land after the last wing breaks.
    if( phase.volleyAt && now >= phase.volleyAt )
    {
      for( const auto& player : party )
        if( player->getId() == phase.marked )
        {
          const auto pos = player->getPos();
          impact( 3817, pos, 65 );
          const float angle = rng.getRandGenerator< int >( 0, 360 ).next() * 0.017453293f;
          for( int i = 0; i < 4; ++i )
            impact( 3818, point( pos, angle + i * 2 * eighth, 5.f ), 130 );
        }
      phase.volleyAt = 0;
    }
    if( wings )
    {
      if( now < phase.due || boss->getCurrentAction() )
        return;
      if( phase.volley == 3 )
      {
        if( actions.handleTargetedAction( *boss, 3812, boss->getId(), 0, 170 ) )
        {
          phase.volley = 0;
          phase.due = now + 8000;
        }
        return;
      }
      phase.marked = randomTarget()->getId();
      marker( phase.marked, 10 );
      phase.volleyAt = now + 3100;
      phase.due = now + 5300;
      ++phase.volley;
      return;
    }

    // Schedule follow-ups only after the parent cast actually resolves.
    if( phase.cast && phase.cast != boss->getCurrentAction() )
    {
      if( !phase.cast->isInterrupted() && !phase.cast->getCastTimeRest() )
      {
        if( phase.cast->getId() == 3813 )
        {
          phase.blast = phase.cast->getPos();
          phase.blastAt = now + 1200;
        }
        else
        {
          phase.comet = 0;
          phase.cometAt = now + 2000;
        }
      }
      phase.cast.reset();
    }
    if( phase.blastAt && now >= phase.blastAt )
    {
      const auto heading = std::atan2( boss->getPos().x - phase.blast.x, boss->getPos().z - phase.blast.z );
      for( int i = 0; i < 8; ++i )
        impact( 3819, phase.blast, 100, std::remainder( heading + eighth * i, 8.f * eighth ) );
      for( const auto& player : party )
        impact( 3816, player->getPos(), 150 );
      phase.blastAt = 0;
    }
    if( phase.cometAt && now >= phase.cometAt )
    {
      if( !phase.comet )
      {
        const auto tank = boss->hateListGetHighest();
        for( const auto& player : party )
          if( player != tank || party.size() == 1 )
            phase.meteors.push_back( player->getId() );
        while( phase.meteors.size() > ( phase.finalPhase ? 3u : 2u ) )
          phase.meteors.erase( phase.meteors.begin() + rng.getRandGenerator< int >( 0, static_cast< int >( phase.meteors.size() ) - 1 ).next() );
        for( auto id : phase.meteors )
          marker( id, 7 );
        phase.impactAt = now + 8000;
      }
      // Two runs of small circles with a pause between them.
      const float angle = rng.getRandGenerator< int >( 0, 7 ).next() * eighth;
      const float radius = rng.getRandGenerator< int >( 0, 3 ).next() * 8.f;
      impact( 3816, point( fight->getPos(), angle, radius ), 150 );
      ++phase.comet;
      phase.cometAt = phase.comet == 14 ? 0 : now + ( phase.comet == 8 ? 1500 : 500 );
    }
    if( phase.impactAt && now >= phase.impactAt )
    {
      for( const auto& player : party )
        if( std::find( phase.meteors.begin(), phase.meteors.end(), player->getId() ) != phase.meteors.end() )
          impact( 4999, player->getPos(), 320 );
      clearMeteors();
      phase.impactAt = 0;
    }

    if( now < phase.due || boss->getCurrentAction() || boss->isFacingLocked() )
      return;
    auto tank = boss->hateListGetHighest();
    if( !tank )
      return;
    // Timings are relative to each successful cast start. A slow tick cannot
    // release a backlog of attacks, and a wipe starts a fresh rotation.
    struct Step { uint32_t action, delay; uint16_t potency; };
    static constexpr Step opening[] = { {3811, 5000, 200}, {3813, 9500, 175}, {3811, 7000, 200}, {3814, 19000, 0} };
    static constexpr Step final[] = { {3811, 5000, 200}, {3813, 7200, 175}, {3813, 9000, 175},
                                      {3811, 7000, 200}, {3814, 19000, 0}, {3811, 7000, 200}, {3812, 9000, 170} };
    const auto& step = phase.finalPhase ? final[ phase.step % std::size( final ) ] : opening[ phase.step % std::size( opening ) ];
    if( step.action == 3811 )
      boss->face( tank->getPos() );
    const auto target = step.action == 3813 ? randomTarget()->getId() : boss->getId();
    if( actions.handleTargetedAction( *boss, step.action, target, 0, step.potency ) )
    {
      if( step.action == 3813 || step.action == 3814 )
        phase.cast = boss->getCurrentAction();
      phase.due = now + step.delay;
      ++phase.step;
    }
  }

  void Dungeon::updateVigilAmbushes( uint64_t now )
  {
    // The Blizzard traps are one-shot effects and must switch off even if the
    // party already advanced to the next route step.
    for( auto it = m_vigil.blizzards.begin(); it != m_vigil.blizzards.end(); )
    {
      if( now < it->second )
      {
        ++it;
        continue;
      }
      if( auto effect = m_instance.getEObjByName( it->first ) )
      {
        effect->setHidden( true );
        effect->setAnimation( 2 );
        effect->setState( 2 );
      }
      it = m_vigil.blizzards.erase( it );
    }

    for( auto it = m_vigil.departures.begin(); it != m_vigil.departures.end(); )
    {
      if( now < it->second )
      {
        ++it;
        continue;
      }
      if( auto wyvern = m_instance.getActiveBNpcByEntityId( it->first ) )
      {
        if( wyvern->getBNpcBaseId() == 1456 )
        {
          if( wyvern->getState() != Entity::BNpcState::Retreat )
          {
            wyvern->setState( Entity::BNpcState::Retreat );
            Network::Util::Packet::sendActorControl( wyvern->getInRangePlayerIds(), wyvern->getId(),
                                                     Network::ActorControl::PlayCharacterActionTimeline, 1827 );
            it->second = now + 4500; // m0163/mon_sp002 runs for 135 frames.
            ++it;
            continue;
          }
          m_instance.getEncounter( "Koshchei" )->removeBNpc( wyvern->getLayoutId() );
        }
        m_instance.removeActor( wyvern );
      }
      it = m_vigil.departures.erase( it );
    }

    // The planner separates the corridor triggers from the actors at the windows.
    // Read their local axes here because three of the four wyvern boxes face east/west.
    struct Ambush {
      size_t step;
      uint32_t range;
      uint32_t actors[ 3 ];
    };
    static constexpr Ambush traps[] = {
      { 0, 4240064, { 4240190 } }, { 0, 4240075, { 4240192 } },
      { 1, 4240078, { 4240197 } }, { 1, 4240080, { 4240201 } },
      { 1, 4240100, { 4004499, 4005249, 4005250 } },
      { 2, 4240136, { 4002759, 4002764, 4002766 } },
      { 2, 4240137, { 4002767, 4002769, 4240155 } }
    };
    for( const auto& trap : traps )
    {
      if( m_step != trap.step || m_vigil.triggered.count( trap.range ) )
        continue;
      auto range = Common::Service< InstanceObjectCache >::ref().getEventRange( trap.range );
      if( !range )
        continue;
      const auto& t = range->header.Transformation;
      const float c = std::cos( t.Rotation.y ), s = std::sin( t.Rotation.y );
      for( const auto& [ id, player ] : m_instance.getPlayers() )
      {
        if( !player->isAlive() || !m_instance.isPlayerBound( id ) || player->getTerritoryId() != m_instance.getGuId() )
          continue;
        const auto pos = player->getPos();
        const float dx = pos.x - t.Translation.x, dz = pos.z - t.Translation.z;
        if( std::abs( c * dx - s * dz ) > t.Scale.x || std::abs( s * dx + c * dz ) > t.Scale.z ||
            std::abs( pos.y - t.Translation.y ) > t.Scale.y )
          continue;

        const bool sprites = trap.actors[ 1 ] != 0;
        for( auto layout : trap.actors )
        {
          if( !layout )
            break;
          // The first three Ice Sprites have more HP than the two later trios.
          const auto hp = !sprites ? 1837 : trap.range == 4240100 ? 5577 : 3820;
          auto actor = m_instance.createBNpcFromLayoutIdNoPush( layout, hp, Common::Enemy );
          if( !actor )
            continue;
          actor->setEncounterHp( hp );
          if( sprites )
          {
            actor->resetFlags( Entity::NoRoam );
            actor->setCombatProfile( 0, 25.f, 3000 );
            m_instance.pushActor( actor );
            actor->aggro( player );
          }
          else
          {
            // The lesser wyvern only strafes the hall. Preserve the layout heading
            // through the wind-up even if the party runs past it.
            actor->resetFlags( Entity::PassiveObject | Entity::Untargetable | Entity::Invincible );
            actor->setInvincibilityType( Common::InvincibilityIgnoreDamage );
            m_instance.pushActor( actor );
            // The hallway variant is 1021. Keep the existing one-second warning
            // so clients can see the newly spawned wyvern before the hit.
            auto trail = Action::make_Action( actor, 1021, 0 );
            trail->setTargetId( actor->getId() );
            trail->setPos( actor->getPos() );
            trail->setRot( actor->getRot() );
            if( trail->init( 125 ) )
            {
              trail->setCastTime( 1000 );
              actor->setCurrentAction( trail );
              trail->start();
            }
            m_vigil.departures[ actor->getId() ] = now + 4500;
          }
        }
        m_vigil.triggered.insert( trap.range );
        const char* blizzard = trap.range == 4240100 ? "Blizzard1" :
                               trap.range == 4240136 ? "Blizzard2" :
                               trap.range == 4240137 ? "Blizzard3" : nullptr;
        if( blizzard )
          if( auto effect = m_instance.getEObjByName( blizzard ) )
          {
            effect->setAnimation( 3 );
            effect->setState( 3 );
            // On 3.3 the gust starts when the shared group becomes visible.
            // Changing the timeline alone leaves the one-shot effect spent.
            effect->setHidden( false );
            m_vigil.blizzards[ blizzard ] = now + 2000;
          }
        break;
      }
    }
  }

  namespace
  {
    // These actors temporarily leave navigation control. Advance in world time
    // and publish intermediate positions, including the final facing before a cast.
    bool moveScriptedActor( Entity::BNpc& actor, const Common::Vector3& target, float speed, uint64_t& movedAt, uint64_t now )
    {
      auto delta = target - actor.getPos();
      const float distance = Common::Util::distance( actor.getPos(), target );
      const float step = now > movedAt ? speed * ( now - movedAt ) / 1000.f : 0.f;
      movedAt = now;
      if( distance > 0.001f )
        actor.setRot( std::atan2( delta.x, delta.z ) );
      const bool arrived = distance <= step || distance <= 0.001f;
      actor.setPos( arrived ? target : actor.getPos() + delta * ( step / distance ) );
      actor.sendPositionUpdate( now );
      return arrived;
    }
  }

  void Dungeon::updateCastrum( uint64_t now )
  {
    auto& state = m_castrum;
    const auto announce = [&]( uint32_t message ) {
      if( !m_instance.getPlayers().empty() )
        m_instance.sendEventLogMessage( *m_instance.getPlayers().begin()->second, m_instance, message );
    };
    const auto spawn = [&]( uint32_t layout, Common::BNpcType type, uint32_t hp ) {
      auto actor = m_instance.createBNpcFromLayoutIdNoPush( layout, hp, type );
      if( actor )
      {
        actor->setEncounterHp( hp );
        actor->setInvincibilityType( Common::InvincibilityIgnoreDamage );
        actor->resetFlags( Entity::PassiveObject | Entity::NoRoam | Entity::Untargetable | Entity::AutoAttackDisabled );
      }
      return actor;
    };

    if( !state.batteryStarted )
    {
      constexpr std::array< uint32_t, 12 > formationLayouts{
        4249645, 4249646, 4249647, 4249648, 4249649, 4249650,
        4317265, 4317266, 4317267, 4317268, 4317269, 4317270
      };
      for( size_t i = 0; i < formationLayouts.size(); ++i )
      {
        if( state.formation[ i ] )
          continue;
        auto actor = m_instance.createBNpcFromLayoutIdNoPush( formationLayouts[ i ], 1, Common::Enemy );
        if( !actor )
          continue;
        actor->setEncounterHp( 1 );
        actor->resetFlags( Entity::Untargetable | Entity::PassiveObject | Entity::Immobile |
                           Entity::NoRoam | Entity::AutoAttackDisabled );
        m_instance.pushActor( actor );
        state.formation[ i ] = actor;
      }
    }

    if( m_instance.getDirectorVar( 8 ) == 1 && m_instance.getDirectorVar( 7 ) == 1 )
    {
      // Cid stops twice on the way to the generator. The second leg is
      // released by the searchlight, independent of the party's speed.
      constexpr uint32_t paths[] = { 4249165, 4374284, 4249166, 4374301, 4249176, 4249183, 4312439 };
      if( !state.cid )
      {
        state.cid = spawn( 4249164, Common::Friendly, 20000 );
        state.wall = spawn( 4249188, Common::Enemy, 25196 );
        state.generator = spawn( 4312520, Common::Enemy, 25196 );
        if( !state.cid || !state.wall || !state.generator )
        {
          state.cid.reset();
          state.wall.reset();
          state.generator.reset();
          return;
        }
        for( auto actor : { state.cid, state.wall, state.generator } )
          m_instance.pushActor( actor );
        state.last = now;
      }
      // Only Cid damages these objectives. Use the observed pre-rework
      // Photon Stream and Magitek Cannon hits, then wait for the last impact.
      const auto breach = [&]( Entity::BNpcPtr& target, bool wall ) {
        if( now < state.nextShot )
          return false;
        if( target->getHp() == 1 )
        {
          m_instance.removeActor( target );
          target.reset();
          state.nextShot = 0;
          state.shots = 0;
          return true;
        }
        const bool cannon = ( state.shots++ % 2 ) == 0;
        const auto action = wall ? ( cannon ? 1204 : 1429 ) : ( cannon ? 1439 : 1438 );
        const unsigned damage = wall ? ( cannon ? 2314 : 586 ) : ( cannon ? 2346 : 583 );
        state.cid->face( target->getPos() );
        playScriptedAction( m_instance, state.cid, action, target );
        target->setHp( target->getHp() > damage ? target->getHp() - damage : 1 );
        state.nextShot = now + ( cannon ? 1900 : 3000 );
        return false;
      };
      if( state.segment == 4 && !( m_instance.getDirectorVar( 2 ) & 2 ) )
      {
        state.last = now;
        return;
      }
      if( state.segment < std::size( paths ) )
      {
        if( state.path.empty() )
          state.path = m_instance.getServerPathPoints( paths[ state.segment ] );
        if( state.point < state.path.size() )
        {
          if( moveScriptedActor( *state.cid, state.path[ state.point ], 6.f, state.last, now ) )
            ++state.point;
          return;
        }
        if( state.segment == 0 )
        {
          if( !breach( state.wall, true ) )
            return;
          openGate( "unknown_17" );
        }
        ++state.segment;
        if( state.segment == 4 && isCurrentObjective( "Searchlightterminal_3" ) )
          m_instance.getEObjByName( "Searchlightterminal_3" )->setHidden( false );
        state.path.clear();
        state.point = 0;
        state.last = now;
        return;
      }

      auto status = m_instance.getEncounter( "Rubricatus" )->getStatus();
      if( ( status != Encounter::EncounterStatus::ACTIVE && status != Encounter::EncounterStatus::SUCCESS ) ||
          !breach( state.generator, false ) )
        return;
      m_instance.setVar( 7, 2 );
      if( isCurrentObjective( "Imperialidentificationkey" ) )
        m_instance.getEObjByName( "Imperialidentificationkey" )->setHidden( false );
      announce( 2143 );
    }

    // A busy viewer can still receive the impact after the three-second
    // descent. Never replay the ship approach after the final hit.
    if( state.batteryStarted && ( state.hits < 6 || !state.pendingCrashViewers.empty() ) )
    {
      for( const auto& [ id, player ] : m_instance.getPlayers() )
      {
        if( !player || !m_instance.canViewDutyMovie( *player ) )
          continue;
        if( state.hits < 6 && state.shipViewers.insert( id ).second )
          m_instance.playDutyMovie( *player, 274, 151, true );
        else if( state.pendingCrashViewers.erase( id ) )
          m_instance.playDutyMovie( *player, 276, 151, true );
      }
    }
    if( !isCurrentObjective( "MarkXLIIIantiaircraftcannon" ) )
      return;
    if( !state.craft )
    {
      state.craft = spawn( 4249660, Common::Enemy, 2778 );
      if( !state.craft )
        return;
      state.origin = state.craft->getPos();
      auto hover = state.origin;
      hover.y += 12.f;
      state.craft->setPos( hover, false );
      m_instance.pushActor( state.craft );
      state.nextCast = now + 3000;
    }
    state.last = now;
    if( state.crash )
    {
      const auto remaining = state.crash > now ? state.crash - now : 0;
      auto pos = state.origin;
      pos.y += remaining * 0.004f;
      state.craft->setPos( pos );
      state.craft->sendPositionUpdate( now );
      if( remaining )
        return;
      m_instance.removeActor( state.craft );
      state.craft.reset();
      announce( 2145 );
      m_instance.setVar( 7, 3 );
      announce( 2143 );
      finishStep();
      state.crash = 0;
      return;
    }

    if( now >= state.nextCast && !state.craft->getCurrentAction() )
    {
      for( const auto& [ id, player ] : m_instance.getPlayers() )
      {
        if( !m_instance.isPlayerBound( id ) || !player->isAlive() ||
            Common::Util::distance( player->getPos(), state.origin ) > 38.f )
          continue;
        auto event = player->getEvent( m_instance.getDirectorId() );
        if( event && event->isCutscene() && event->acceptsReturn( 3 ) )
          continue;
        auto cast = Action::make_Action( state.craft, 679, 0 );
        cast->setTargetId( id );
        cast->setPos( player->getPos() );
        if( cast->init( 85 ) )
        {
          if( cast->hasCastTime() )
            state.craft->setCurrentAction( cast );
          cast->start();
        }
        state.nextCast = now + 3200;
        break;
      }
    }
  }

  void Dungeon::fireCastrumBattery( Entity::Player& player, Entity::EventObject& object )
  {
    auto& state = m_castrum;
    if( !state.craft || state.crash )
      return;
    Action::ActionResultBuilder shot( player.getAsPlayer(), 1437, 0.f, m_instance.getNextActionResultId(), 0 );
    const auto layout = object.getBaseId() == 2000595 ? 4308645u : object.getBaseId() == 2000600 ? 4308649u : 4308651u;
    auto cannon = m_instance.getActiveBNpcByLayoutId( layout );
    if( !cannon )
      return;
    shot.setCastActorId( cannon->getId() );
    shot.setCastPosition( cannon->getPos(), cannon->getRotUInt16() );
    shot.setMainTarget( state.craft->getId() );
    shot.sendActionResults( { state.craft } );
    ++state.hits;
    state.craft->setHp( std::max( 1u, 2778u - state.hits * 463u ) );
    if( state.hits < 6 )
      m_instance.sendEventLogMessage( player, m_instance, state.hits == 3 ? 2172 : 2171 );
    else
    {
      for( const auto& gun : m_steps[ m_step ].objects )
        m_instance.getEObjByName( gun )->setHidden( true );
      if( auto cast = state.craft->getCurrentAction() )
      {
        cast->interrupt();
        state.craft->setCurrentAction( nullptr );
      }
      for( const auto& [ id, viewer ] : m_instance.getPlayers() )
        if( viewer && m_instance.isPlayerBound( id ) )
          state.pendingCrashViewers.insert( id );
      state.crash = state.last + 3000;
    }
  }

  namespace
  {
    // Each loader services the inner and outer cannon on its own side.
    constexpr uint32_t artilleryLayouts[] = { 4302687, 4302686, 4302689, 4302690, 4302729, 4302731 };
    constexpr const char* missileRacks[] = { "Magitekmissile", "Magitekmissile_1" };
    constexpr uint64_t deliveryMs = 3000;
  }

  void Dungeon::updateCastrumArtillery( uint64_t now )
  {
    auto fight = m_instance.getEncounter( "MagitekArmor" );
    auto armor = fight->getBNpc( 4249676 );
    auto& guns = m_artillery;
    const auto id = armor && armor->isAlive() && fight->getStatus() == Encounter::EncounterStatus::ACTIVE
                    ? armor->getId() : 0;
    if( id != guns.armorId )
    {
      guns = {};
      guns.armorId = id;
      for( auto rack : missileRacks )
        m_instance.getEObjByName( rack )->setHidden( !id );
      if( id && !m_instance.getPlayers().empty() )
        m_instance.sendEventLogMessage( *m_instance.getPlayers().begin()->second, m_instance, 2178 );
    }
    if( !id )
      return;
    guns.now = now;
    const auto& players = m_instance.getPlayers();
    const auto expired = [&]( const auto& aim ) {
      auto player = players.find( aim.first );
      if( player == players.end() || !player->second || !player->second->isAlive() ||
          !m_instance.isPlayerBound( aim.first ) || player->second->getTerritoryId() != m_instance.getGuId() )
        return true;
      for( size_t i = 0; i < guns.loaded.size(); ++i )
      {
        auto gun = fight->getBNpc( artilleryLayouts[ i ] );
        if( guns.loaded[ i ] && gun && gun->isAlive() && gun->getId() == aim.second )
          return Common::Util::distance( player->second->getPos(), gun->getPos() ) > 7.f;
      }
      return true;
    };
    for( auto it = guns.aims.begin(); it != guns.aims.end(); )
      it = expired( *it ) ? guns.aims.erase( it ) : std::next( it );
    const auto announce = [&]( uint32_t message ) {
      if( !m_instance.getPlayers().empty() )
        m_instance.sendEventLogMessage( *m_instance.getPlayers().begin()->second, m_instance, message );
    };
    for( size_t i = 0; i < guns.restore.size(); ++i )
    {
      auto actor = fight->getBNpc( artilleryLayouts[ i ] );
      if( actor && actor->isAlive() )
        continue;
      auto& repair = guns.restore[ i ];
      if( !repair )
      {
        const bool loader = i >= 4;
        if( loader )
        {
          guns.loaders[ i - 4 ] = {};
          if( actor )
          {
            // Detonation hits nearby operators and friendly cannons, including
            // an empty one. Resolve it once per wreck, before starting repairs.
            Action::ActionResultBuilder blast( actor, 1275, 0.f, m_instance.getNextActionResultId(), 0 );
            blast.setMainTarget( actor->getId() );
            std::vector< Entity::CharaPtr > hits;
            const auto strike = [&]( Entity::CharaPtr victim, uint32_t damage ) {
              if( victim && victim->isAlive() && Common::Util::distance( actor->getPos(), victim->getPos() ) <= 6.f )
              {
                hits.push_back( victim );
                blast.fixedDamage( hits.back(), damage );
              }
            };
            for( const auto& [ playerId, player ] : m_instance.getPlayers() )
              if( m_instance.isPlayerBound( playerId ) )
                strike( player, 99 );
            for( size_t j = 0; j < guns.loaded.size(); ++j )
              strike( fight->getBNpc( artilleryLayouts[ j ] ), 132 );
            blast.sendActionResults( hits );
          }
        }
        else
          guns.loaded[ i ] = false;
        if( loader )
          announce( 2183 );
        repair = now + 15000;
      }
      if( now >= repair && fight->spawnParticipant( artilleryLayouts[ i ] ) )
      {
        repair = 0;
      }
    }

    for( size_t side = 0; side < guns.loaders.size(); ++side )
    {
      auto& trip = guns.loaders[ side ];
      if( !trip.destination )
        continue;
      const auto i = trip.destination - 1;
      auto loader = fight->getBNpc( artilleryLayouts[ 4 + side ] );
      auto gun = fight->getBNpc( artilleryLayouts[ i ] );
      if( !loader || !loader->isAlive() )
        continue;
      if( !trip.home && ( !gun || !gun->isAlive() || now >= trip.arrival ) )
      {
        if( gun && gun->isAlive() )
        {
          guns.loaded[ i ] = true;
          gun->removeFlag( Entity::Untargetable );
          announce( 2185 );
          announce( 2181 );
        }
        trip.home = now + deliveryMs;
        trip.start = loader->getPos();
      }
      const auto end = trip.home ? trip.home : trip.arrival;
      const auto target = trip.home ? loader->getSpawnPos() : gun->getPos();
      const float fraction = end > now ? 1.f - float( end - now ) / deliveryMs : 1.f;
      loader->face( target );
      loader->setPos( trip.start + ( target - trip.start ) * fraction );
      loader->sendPositionUpdate( now );
      if( trip.home && now >= trip.home )
        trip = {};
    }
  }

  void Dungeon::loadCastrumMissile( Entity::Player& player, size_t side )
  {
    auto& guns = m_artillery;
    auto& trip = guns.loaders[ side ];
    auto fight = m_instance.getEncounter( "MagitekArmor" );
    auto armor = fight->getBNpc( 4249676 );
    auto loader = fight->getBNpc( artilleryLayouts[ 4 + side ] );
    if( !armor || armor->getId() != guns.armorId || !armor->isAlive() ||
        fight->getStatus() != Encounter::EncounterStatus::ACTIVE || !loader || !loader->isAlive() || trip.destination )
      return;
    for( size_t i = side * 2; i < side * 2 + 2; ++i )
    {
      auto gun = fight->getBNpc( artilleryLayouts[ i ] );
      if( guns.loaded[ i ] || !gun || !gun->isAlive() )
        continue;
      trip.destination = static_cast< uint32_t >( i + 1 );
      trip.arrival = guns.now + deliveryMs;
      trip.start = loader->getPos();
      m_instance.sendEventLogMessage( player, m_instance, 2184 );
      m_instance.sendEventLogMessage( player, m_instance, 2179 );
      return;
    }
  }

  bool Dungeon::startCastrumGun( Entity::Player& player, uint32_t entityId )
  {
    auto& guns = m_artillery;
    if( m_instance.getInstanceContentId() != 15 ||
        m_instance.getState() != InstanceContentState::DutyInProgress ||
        !m_instance.isPlayerBound( player.getId() ) || player.getTerritoryId() != m_instance.getGuId() ||
        !player.isAlive() || player.hasAction() )
      return false;
    auto fight = m_instance.getEncounter( "MagitekArmor" );
    auto armor = fight->getBNpc( 4249676 );
    if( !guns.armorId || fight->getStatus() != Encounter::EncounterStatus::ACTIVE ||
        !armor || !armor->isAlive() || armor->getId() != guns.armorId )
      return false;
    for( size_t i = 0; i < guns.loaded.size(); ++i )
    {
      auto gun = fight->getBNpc( artilleryLayouts[ i ] );
      if( !guns.loaded[ i ] || !gun || gun->getId() != entityId || !gun->isAlive() ||
          Common::Util::distance( player.getPos(), gun->getPos() ) > 7.f )
        continue;

      guns.aims[ player.getId() ] = gun->getId();
      auto packet = Network::Packets::makeZonePacket<
        Network::Packets::WorldPackets::Server::FFXIVIpcBallistaStart >( player.getId() );
      auto& data = packet->data();
      data.DataIndex = 3;
      data.PosX = Common::Util::floatToUInt16( gun->getPos().x );
      data.PosY = Common::Util::floatToUInt16( gun->getPos().y );
      data.PosZ = Common::Util::floatToUInt16( gun->getPos().z );
      data.Dir = gun->getRotUInt16();
      data.Radius = 60;
      data.EntityId = gun->getId();
      Manager::server().queueForPlayer( player.getCharacterId(), packet );
      return true;
    }
    return false;
  }

  bool Dungeon::fireCastrumGun( Entity::Player& player, const Common::Vector3& pos, uint32_t requestId )
  {
    auto& guns = m_artillery;
    auto aim = guns.aims.find( player.getId() );
    if( aim == guns.aims.end() || m_instance.getInstanceContentId() != 15 ||
        m_instance.getState() != InstanceContentState::DutyInProgress ||
        !m_instance.isPlayerBound( player.getId() ) || player.getTerritoryId() != m_instance.getGuId() ||
        !player.isAlive() || player.hasAction() )
      return false;
    auto fight = m_instance.getEncounter( "MagitekArmor" );
    auto armor = fight->getBNpc( 4249676 );
    if( !guns.armorId || fight->getStatus() != Encounter::EncounterStatus::ACTIVE ||
        !armor || !armor->isAlive() || armor->getId() != guns.armorId )
      return false;
    Entity::BNpcPtr gun;
    size_t slot = guns.loaded.size();
    for( size_t i = 0; i < guns.loaded.size(); ++i )
    {
      auto candidate = fight->getBNpc( artilleryLayouts[ i ] );
      if( !guns.loaded[ i ] || !candidate || candidate->getId() != aim->second || !candidate->isAlive() )
        continue;
      gun = candidate;
      slot = i;
      break;
    }
    if( !gun || Common::Util::distance( player.getPos(), gun->getPos() ) > 7.f )
      return false;
    if( !std::isfinite( pos.x ) || !std::isfinite( pos.y ) || !std::isfinite( pos.z ) ||
        Common::Util::distance( pos, gun->getPos() ) > 40.f ||
        std::abs( pos.y - armor->getPos().y ) > 6.f )
      return false;

    guns.loaded[ slot ] = false;
    gun->setFlag( Entity::Untargetable );
    for( auto it = guns.aims.begin(); it != guns.aims.end(); )
      it = it->second == gun->getId() ? guns.aims.erase( it ) : std::next( it );

    Action::ActionResultBuilder cannon( player.getAsPlayer(), 1437, 0.f, m_instance.getNextActionResultId(), requestId );
    cannon.setBallistaId( gun->getId() );
    cannon.setCastPosition( pos, gun->getRotUInt16() );
    std::vector< Entity::CharaPtr > hits;
    if( Common::Util::distance( pos, armor->getPos() ) <= 6.f )
    {
      Entity::CharaPtr target = armor;
      cannon.setMainTarget( armor->getId() );
      cannon.fixedDamage( target, 3000 );
      hits.push_back( target );
    }
    cannon.sendActionResults( hits );
    return true;
  }

  void Dungeon::updateChudoYudo( uint64_t now )
  {
    using Phase = Swinge::Phase;
    auto fight = m_instance.getEncounter( "ChudoYudo" );
    auto boss = fight->getBNpc( 4000969 );
    auto& run = m_swinge;
    if( !boss || !boss->isAlive() || fight->getStatus() != Encounter::EncounterStatus::ACTIVE )
    {
      if( boss && boss->getId() == run.bossId && run.addedFlags )
        boss->removeFlag( run.addedFlags );
      run = {};
      return;
    }
    if( run.bossId != boss->getId() )
    {
      run = {};
      run.bossId = boss->getId();
      // Start moving before the next Rake. Swinge starts at about 24s.
      run.due = now + 21500;
    }
    if( now < run.due || boss->getCurrentAction() || boss->isFacingLocked() )
      return;

    const auto center = fight->getPos();
    switch( run.phase )
    {
      case Phase::Ground:
      {
        if( !boss->hateListGetHighest() )
          return;
        // Alternate sides of the snow-covered floor. Rake and Lion's Breath
        // resume only once the entire Swinge sequence has finished.
        const auto sides = m_instance.getServerPathPoints( 85011001 );
        if( sides.size() < 2 )
          return;
        run.destination = boss->getPos().x > center.x ? sides.front() : sides.back();
        run.addedFlags = ( Entity::Immobile | Entity::TurningDisabled | Entity::AutoAttackDisabled ) & ~boss->getFlags();
        boss->setFlag( run.addedFlags );
        run.remaining = boss->getHpPercent() <= 50 ? 2 : 1;
        run.movedAt = now;
        run.phase = Phase::Run;
        break;
      }
      case Phase::Run:
        if( moveScriptedActor( *boss, run.destination, 10.f, run.movedAt, now ) )
        {
          boss->face( center );
          run.due = now + 500;
          run.phase = Phase::Cast;
        }
        break;
      case Phase::Cast:
        boss->sendPositionUpdate( now );
        if( !Common::Service< Manager::ActionMgr >::ref().handleTargetedAction( *boss, 903, boss->getId(), 0, 230 ) )
          return;
        if( !--run.remaining )
          run.phase = Phase::Recover;
        run.due = now + 5100;
        break;
      case Phase::Recover:
        boss->removeFlag( run.addedFlags );
        run.addedFlags = 0;
        run.phase = Phase::Ground;
        run.due = now + 26500;
        break;
    }
  }

  void Dungeon::updateKoshchei( uint64_t now )
  {
    auto fight = m_instance.getEncounter( "Koshchei" );
    auto boss = fight->getBNpc( 4240164 );
    auto wind = fight->getBNpc( 4257042 );
    auto& storm = m_typhoon;
    const bool active = boss && boss->isAlive() && wind && fight->getStatus() == Encounter::EncounterStatus::ACTIVE;
    if( !active || storm.bossId != boss->getId() )
    {
      storm = {};
      if( !active )
        return;
      storm.bossId = boss->getId();
    }

    // Let the cannon hit and departure play before opening another lane.
    // Key by entity so a wipe cannot despawn the next pull's visitor.
    for( auto layout : { 4240177, 4240179, 4240180 } )
      if( auto visitor = fight->getBNpc( layout ); visitor && visitor->hasFlag( Entity::PassiveObject ) )
        m_vigil.departures.emplace( visitor->getId(), now + 733 ); // Cannon hit VFX at frame 22.

    // 1019 is the wyvern's summon. 1020 is the smaller, damaging whirlwind
    // and has its own moving caster in the 3.3 layout.
    auto current = boss->getCurrentAction();
    auto last = storm.cast;
    storm.cast = current && current->getId() == 1019 ? current : nullptr;
    if( last && last != current && !last->isInterrupted() && !last->getCastTimeRest() )
    {
      auto target = boss->hateListGetHighest();
      if( !target )
        return;
      wind->setPos( boss->getPos() );
      storm.destination = target->getPos();
      storm.movedAt = storm.pulseAt = now;
      storm.expires = now + 15000;
    }
    if( now >= storm.expires )
      return;
    if( moveScriptedActor( *wind, storm.destination, 2.f, storm.movedAt, now ) )
    {
      auto& rng = Common::Service< Common::Random::RNGMgr >::ref();
      storm.destination = fight->getPos();
      storm.destination.x += rng.getRandGenerator< int >( -12, 6 ).next();
      storm.destination.z += rng.getRandGenerator< int >( -8, 8 ).next();
    }
    if( now >= storm.pulseAt )
    {
      Common::Service< Manager::ActionMgr >::ref().handleTargetedAction( *wind, 1020, wind->getId(), 0, 78 );
      storm.pulseAt = now + 2000;
    }
  }

  void Dungeon::updateIsgebind( uint64_t now )
  {
    using Phase = IsgebindFlight::Phase;
    auto fight = m_instance.getEncounter( "Isgebind" );
    auto boss = fight->getBNpc( 4001014 );
    auto helper = fight->getBNpc( 4270034 );
    auto& flight = m_isgebind;
    const bool active = boss && boss->isAlive() && helper && fight->getStatus() == Encounter::EncounterStatus::ACTIVE;
    const bool reset = !active || flight.bossId != boss->getId();
    while( !m_icePools.empty() && ( reset || now >= m_icePools.front().expires ) )
    {
      m_instance.removeActor( m_icePools.front().actor );
      m_icePools.pop_front();
    }
    if( reset )
    {
      flight = {};
      if( !active )
        return;
      flight.bossId = boss->getId();
    }

    // Both versions of Sheet of Ice leave a patch at the original marker.
    // Wait for resolution so a cancelled cast never creates a hazard.
    auto current = boss->getCurrentAction();
    if( current && current->getId() == 1023 && ( flight.sheets.empty() || flight.sheets.back() != current ) )
      flight.sheets.push_back( current );
    for( auto it = flight.sheets.begin(); it != flight.sheets.end(); )
    {
      const auto& cast = *it;
      // At the exact cast deadline the timer can read zero while the slot
      // still owns the cast. Only create a patch after the slot releases it.
      const auto& slots = helper->getSubActors();
      if( current == cast || std::any_of( slots.begin(), slots.end(), [&]( const auto& slot ) { return slot.pAction == cast; } ) )
      {
        ++it;
        continue;
      }
      if( !cast->isInterrupted() && !cast->getCastTimeRest() )
      {
        const auto expires = now + 30000;
        auto pool = std::make_shared< IsgebindIce >( m_instance.getNextActorId(), cast->getId(), boss, helper,
                                                     cast->getPos(), expires );
        m_instance.pushActor( pool );
        m_icePools.push_back( { pool, expires } );
      }
      it = flight.sheets.erase( it );
    }
    if( !m_icePools.empty() )
      for( const auto& actor : dungeonParty( m_instance ) )
      {
        auto player = actor->getAsPlayer();
        if( !player || !player->isAlive() || player->hasStatusEffect( 268 ) )
          continue;
        for( const auto& pool : m_icePools )
          if( onPanel( player->getPos(), pool.actor->getPos(), 5.f ) )
          {
            auto frost = StatusEffect::make_StatusEffect( 268, boss, player, 6000, 3000 );
            frost->registerTickEffect( Common::ParamModifier::TickDamage, pool.actor->getActionPotency() );
            player->addStatusEffect( frost );
            break;
          }
      }

    if( now < flight.due || current )
      return;
    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    auto& rng = Common::Service< Common::Random::RNGMgr >::ref();
    switch( flight.phase )
    {
      case Phase::Ground:
      {
        // One flyby at 85%, then the two ice volleys and crossing lanes at 40%.
        static constexpr unsigned thresholds[] = { 85, 40 };
        if( flight.flight >= std::size( thresholds ) || boss->getHpPercent() > thresholds[ flight.flight ] ||
            !boss->hateListGetHighest() || boss->isFacingLocked() )
          return;
        // The dragon's own timeline lifts it out of view. Leave the actor
        // in combat but take it off the navmesh for the whole flight.
        if( !actions.handleTargetedAction( *boss, 565, boss->getId(), 0 ) )
          return;
        flight.landing = boss->getPos();
        flight.addedFlags = ( Entity::Immobile | Entity::TurningDisabled | Entity::AutoAttackDisabled |
                              Entity::Untargetable ) & ~boss->getFlags();
        boss->setFlag( flight.addedFlags );
        boss->setInvincibilityType( Common::InvincibilityIgnoreDamage );
        ++flight.flight;
        flight.pass = flight.volley = 0;
        flight.side = rng.getRandGenerator< int >( 0, 3 ).next();
        const bool late = flight.flight == 2;
        flight.phase = late ? Phase::Ice : Phase::Approach;
        flight.due = now + ( late ? 4000 : 5000 );
        break;
      }
      case Phase::Ice:
      {
        // The helper has four separate client cast slots. Snapshot the
        // party again for the second volley, including offline companions.
        size_t slot = 0;
        for( const auto& actor : dungeonParty( m_instance ) )
        {
          auto player = actor->getAsPlayer();
          if( !player || !player->isAlive() || !fight->isPositionInside( player->getPos() ) )
            continue;
          auto sheet = helper->getSubActor( "Sheet" + std::to_string( ++slot ) );
          if( !sheet )
            break;
          if( actions.handleSubActorAction( *helper, *sheet, 1024, 0, player->getPos() ) && sheet->pAction )
            flight.sheets.push_back( sheet->pAction );
        }
        if( ++flight.volley == 2 )
          flight.phase = Phase::Approach;
        flight.due = now + 4000;
        break;
      }
      case Phase::Approach:
      {
        // The 3.3 mon_sp019 animation carries the dragon across the lane.
        // Set the origin before RequestCast so the client omen, animation
        // and damage all use the same heading. Never chase the victim.
        // Each side has three directed flight lanes, ordered left to right.
        const auto lane = rng.getRandGenerator< int >( 0, 2 ).next();
        const auto route = m_instance.getServerPathPoints( 85011010 + 3 * flight.side + lane );
        if( route.size() < 2 )
        {
          flight.phase = Phase::Return;
          return;
        }
        const auto& origin = route.front();
        const auto dir = route.back() - origin;
        // Takeoff and each flyby leave Isgebind hidden on 3.3. Play warp_end
        // at the new heading before each cast or the lane and flyby stay hidden.
        boss->setRot( std::atan2( dir.x, dir.z ) );
        boss->warpTo( origin );
        Network::Util::Packet::sendActorControl( boss->getInRangePlayerIds(), boss->getId(),
                                                 Network::ActorControl::PlayCharacterActionTimeline, 4610 );
        flight.phase = Phase::Cauterize;
        flight.due = now + 500;
        break;
      }
      case Phase::Cauterize:
        if( !actions.handleTargetedAction( *boss, 1026, boss->getId(), 0 ) )
          return;
        if( ++flight.pass == 1 && flight.flight == 2 )
        {
          flight.side = ( flight.side + 1 ) % 4;
          flight.phase = Phase::Approach;
          flight.due = now + 6000;
        }
        else
        {
          flight.phase = Phase::Return;
          flight.due = now + 8000;
        }
        break;
      case Phase::Return:
      {
        auto tank = boss->hateListGetHighest();
        if( tank && tank->isAlive() && fight->isPositionInside( tank->getPos() ) )
          flight.landing = tank->getPos();
        boss->setPos( flight.landing );
        boss->sendPositionUpdate( now );
        flight.phase = Phase::Touchdown;
        flight.due = now + 500;
        break;
      }
      case Phase::Touchdown:
        if( !actions.handleTargetedAction( *boss, 1027, boss->getId(), 0 ) )
          return;
        flight.phase = Phase::Recovery;
        flight.due = now + 2000;
        break;
      case Phase::Recovery:
        boss->removeFlag( flight.addedFlags );
        boss->setInvincibilityType( Common::InvincibilityNone );
        flight.phase = Phase::Ground;
        // A large hit can cross several thresholds. Give the party a
        // ground phase between flights even when another one is already due.
        flight.due = now + 10000;
        break;
    }
  }

  void Dungeon::updateGraffias( uint64_t now )
  {
    auto fight = m_instance.getEncounter( "Graffias" );
    auto boss = fight->getBNpc( 3446839 );
    const bool active = boss && boss->isAlive() && fight->getStatus() == Encounter::EncounterStatus::ACTIVE;
    auto tail = fight->getBNpc( 3877515 );
    const bool exposed = active && tail && tail->isAlive();
    if( m_poisonPool && ( !exposed || now >= m_nextPool || boss->getId() != m_graffiasId ) )
    {
      m_instance.removeActor( m_poisonPool );
      m_poisonPool.reset();
    }
    if( !active || boss->getId() != m_graffiasId )
    {
      for( auto& pod : m_bossPods )
        if( m_instance.getActiveBNpcByEntityId( pod->getId() ) == pod )
          m_instance.removeActor( pod );
      m_bossPods.clear();
      m_stickyWeb.reset();
      m_deadlyThrust.reset();
      m_graffiasId = active ? boss->getId() : 0;
      if( !active )
        return;

      // The room's perimeter pods are dormant until the pull, and return on a wipe.
      for( auto layout : { 3853665, 3853667, 3853673, 3853675, 3853678, 3853684, 3853686,
                           3853694, 3853697, 3853698, 3853699, 3853700, 3925378 } )
      {
        if( auto pod = m_instance.createBNpcFromLayoutIdNoPush( layout, 595, Common::Enemy ) )
        {
          pod->resetFlags( Entity::PassiveObject );
          m_instance.pushActor( pod );
          m_bossPods.push_back( pod );
        }
      }
    }

    // Only completed casts produce a hazard. Retain the original Web target
    // even if the tank has regained enmity by the time the cast resolves.
    auto resolved = []( Action::ActionPtr& pending, const Entity::BNpcPtr& source, uint32_t id ) {
      auto current = source->getCurrentAction();
      auto last = pending;
      pending = current && current->getId() == id ? current : nullptr;
      return last && last != current && !last->isInterrupted() && !last->getCastTimeRest() ? last : nullptr;
    };
    if( auto web = resolved( m_stickyWeb, boss, 698 ) )
    {
      auto target = boss->lookupTargetById( web->getTargetId() );
      auto pod = m_instance.createBNpcFromLayoutIdNoPush( 3656521, 595, Common::Enemy );
      if( pod && target && target->isPlayer() )
      {
        pod->resetFlags( Entity::PassiveObject );
        pod->setPos( target->getPos(), false );
        m_instance.pushActor( pod );
        m_bossPods.push_back( pod );
      }
    }

    if( !exposed )
      m_deadlyThrust.reset();
    else if( resolved( m_deadlyThrust, boss, 702 ) && !m_poisonPool )
    {
      m_poisonPool = std::make_shared< Entity::AreaObject >( m_instance.getNextActorId(), 703, 45, 196,
                                                             6.f, boss, boss->getPos() );
      m_instance.pushActor( m_poisonPool );
      m_nextPool = now + 15000;
    }
    if( m_poisonPool )
    {
      for( const auto& target : dungeonParty( m_instance ) )
      {
        auto player = target->getAsPlayer();
        if( !player || !player->isAlive() || player->getTerritoryId() != m_instance.getGuId() ||
            player->hasStatusEffect( 18 ) || !onPanel( player->getPos(), m_poisonPool->getPos(), 6.f ) )
          continue;
        auto poison = StatusEffect::make_StatusEffect( 18, boss, player, 6500, 3000 );
        poison->registerTickEffect( Common::ParamModifier::TickDamage, m_poisonPool->getActionPotency() );
        player->addStatusEffect( poison );
      }
    }
  }

  void Dungeon::updateBattrap( uint64_t now )
  {
    auto fight = m_instance.getEncounter( "ToxicBattrap" );
    auto boss = fight->getBNpc( 3746647 );
    const bool active = boss && boss->isAlive() && boss->hateListGetHighest() &&
                        fight->getStatus() != Encounter::EncounterStatus::FAIL;
    if( m_poisonPool && ( !active || now >= m_nextPool || boss->getId() != m_poisonPool->getOwnerId() ) )
    {
      m_instance.removeActor( m_poisonPool );
      m_poisonPool.reset();
    }
    if( !active )
      return;

    // Leave the pool where the plant stood so the party can pull it away.
    constexpr float radius = 5.f;
    if( !m_poisonPool )
    {
      m_poisonPool = std::make_shared< Entity::AreaObject >( m_instance.getNextActorId(), 563, 35, 196,
                                                             radius, boss, boss->getPos() );
      m_instance.pushActor( m_poisonPool );
      m_nextPool = now + 15000;
    }
    std::set< Entity::GameObjectPtr > targets;
    for( const auto& [ id, player ] : m_instance.getPlayers() )
    {
      targets.insert( player );
      OfflineParty::addActionTargets( *player, targets, false, false );
    }
    for( const auto& actor : targets )
    {
      auto player = actor->getAsPlayer();
      if( !player || !player->isAlive() || player->getTerritoryId() != m_instance.getGuId() ||
          player->hasStatusEffect( 18 ) || !onPanel( player->getPos(), m_poisonPool->getPos(), radius ) )
        continue;
      auto poison = StatusEffect::make_StatusEffect( 18, boss, player, 6500, 3000 );
      poison->registerTickEffect( Common::ParamModifier::TickDamage, m_poisonPool->getActionPotency() );
      player->addStatusEffect( poison );
    }
  }

  void Dungeon::updateRedbellies( uint64_t now )
  {
    auto fight = m_instance.getEncounter( "Swarmpoint" );
    auto boss = fight->getBNpc( 2083864 );
    if( !boss || !boss->isAlive() || fight->getStatus() == Encounter::EncounterStatus::FAIL )
      return;
    auto target = boss->hateListGetHighest();
    const bool cast = now >= m_nextChanterCast;
    if( cast )
      m_nextChanterCast = now + 5000;
    for( const auto& [ id, npc ] : m_instance.getBNpcs() )
    {
      if( !npc->isAlive() || fight->getBNpc( npc->getLayoutId() ) != npc )
        continue;
      // The approach uses the layout link groups. Only the leader calls the
      // surviving outlaws, and an existing tank keeps its target.
      if( target && target->isAlive() && !npc->hateListGetHighest() )
        npc->aggro( target );
      // Chanter 148 carries a sword and shield. Only staff users cast Cure.
      if( !cast || npc->getBNpcNameId() != 84 || ( npc->getWeaponMain() & 0xffff ) != 801 ||
          !npc->hateListGetHighest() || npc->getCurrentAction() ||
          npc->hasStatusEffectByFlag( Common::StatusEffectFlag::LockActions ) )
        continue;
      Entity::BNpcPtr wounded;
      for( const auto& [ allyId, ally ] : m_instance.getBNpcs() )
      {
        if( !ally->isAlive() || !ally->hateListGetHighest() || ally->getHpPercent() >= 85 ||
            fight->getBNpc( ally->getLayoutId() ) != ally || Common::Util::distance( npc->getPos(), ally->getPos() ) > 30.f )
          continue;
        if( !wounded || ally->getHpPercent() < wounded->getHpPercent() )
          wounded = ally;
      }
      if( wounded )
        Common::Service< Manager::ActionMgr >::ref().handleTargetedAction( *npc, 1009, wounded->getId(), 0 );
    }
  }

  void Dungeon::updateGoblinBombs( const std::string& key, uint64_t now )
  {
    auto fight = m_instance.getEncounter( key );
    // The attackable layout and the solid crate share a bound instance.
    // Open the path as soon as the crate falls, before the guards die.
    for( const auto& name : m_steps[ m_step ].open )
    {
      auto gate = m_instance.getEObjByName( name );
      const auto& actors = m_instance.getBNpcs();
      const auto crate = std::find_if( actors.begin(), actors.end(), [ & ]( const auto& entry ) {
        const auto& npc = entry.second;
        return npc->getBoundInstanceId() == gate->getBoundInstanceId() && npc->isAlive() &&
               fight->getBNpc( npc->getLayoutId() ) == npc;
      } );
      const bool closed = crate != actors.end();
      const uint8_t state = closed ? 13 : 8;
      if( gate->getState() != state )
        gate->setState( state );
      // Allow attacks on the current crate while it still blocks targets behind it.
      gate->setBarrier( closed, closed ? crate->second->getId() : 0 );
    }
    if( fight->getStatus() != Encounter::EncounterStatus::ACTIVE )
    {
      m_nextBombVolley = 0;
      m_largeBombThrown = false;
      return;
    }
    if( !m_nextBombVolley )
      m_nextBombVolley = now + 1500;
    if( now < m_nextBombVolley )
      return;

    // Each fixed bomb layout casts its own ground circle.
    auto boss = fight->getBNpc( 3649693 );
    const bool large = boss && boss->getHpPercent() <= 15 && !m_largeBombThrown;
    size_t count = 2;
    if( boss )
      count = large ? 1 : 3 + 3 * std::min( 3, ( 100 - static_cast< int >( boss->getHpPercent() ) ) / 25 );
    m_nextBombVolley = now + ( boss ? 6500 : 5000 );
    Entity::CharaPtr target;
    std::vector< Entity::BNpcPtr > bombs;
    for( const auto& [ id, npc ] : m_instance.getBNpcs() )
    {
      if( !npc->isAlive() || fight->getBNpc( npc->getLayoutId() ) != npc )
        continue;
      if( npc->getBNpcNameId() == 1385 )
        bombs.push_back( npc );
      else if( !target )
        target = npc->hateListGetHighest();
    }
    if( !target || bombs.empty() )
      return;
    std::sort( bombs.begin(), bombs.end(), [ & ]( const auto& a, const auto& b ) {
      return Common::Util::distance( a->getPos(), target->getPos() ) < Common::Util::distance( b->getPos(), target->getPos() );
    } );
    std::vector< Common::Vector3 > selected;
    for( auto& bomb : bombs )
    {
      // Some layouts almost coincide. Do not stack unavoidable hits there.
      if( std::any_of( selected.begin(), selected.end(), [ & ]( const auto& pos ) {
            return Common::Util::distance( pos, bomb->getPos() ) < 4.f;
          } ) )
        continue;
      if( Common::Service< Manager::ActionMgr >::ref().handleTargetedAction(
            *bomb, large ? 1921 : 405, bomb->getId(), 0 ) )
      {
        selected.push_back( bomb->getPos() );
        if( large )
          m_largeBombThrown = true;
        if( selected.size() == count )
          break;
      }
    }
  }

  std::string Dungeon::startBossTest( Entity::Player& player, const std::string& choice )
  {
    if( !Common::isOfflineSession() || m_instance.getInstanceContentId() != 3 )
      return "Boss testing is available in offline Copperbell Mines.";

    struct Start
    {
      const char* key;
      Common::Vector3 position;
      float rotation;
      uint8_t firesand;
    };
    static const Start starts[] = {
      { "Kottos", { 43.f, -9.7f, -123.f }, 0.f, 0 },
      { "Ire", { 35.f, -38.f, 83.f }, 0.f, 1 },
      { "Gyges", { -93.f, -57.8f, 58.f }, -3.14f, 0 }
    };
    const Start* start = nullptr;
    if( choice == "1" || choice == "kottos" )
      start = &starts[ 0 ];
    else if( choice == "2" || choice == "ire" )
      start = &starts[ 1 ];
    else if( choice.empty() || choice == "3" || choice == "gyges" )
      start = &starts[ 2 ];
    else
      return "Use !boss 1 for Kottos, !boss 2 for Ichorous Ire or !boss for Gyges.";

    if( m_step || !m_used.empty() || !m_instance.isPlayerBound( player.getId() ) ||
        player.getTerritoryId() != m_instance.getGuId() || m_instance.getInstancePlayerCount() != 1 )
      return "Use !boss at the start of a fresh Copperbell run.";
    if( m_instance.getState() != InstanceContentState::DutyInProgress || !player.isLoadingComplete() ||
        !player.isAlive() || player.isInCombat() || player.hasAction() || player.isOccupiedByEvent() ||
        player.hasCondition( Common::PlayerCondition::BetweenAreas ) )
      return "Wait until the duty starts and you are out of combat before using !boss.";
    for( const auto& key : m_optional )
      if( m_instance.getEncounter( key )->getStatus() != Encounter::EncounterStatus::IDLE )
        return "Use !boss before pulling the first group.";

    const auto target = std::find_if( m_steps.begin(), m_steps.end(), [ & ]( const Step& step ) {
      return step.encounters.size() == 1 && step.encounters.front() == start->key;
    } );
    if( target == m_steps.end() )
      return "The selected encounter is missing from this duty.";

    // Skip route steps without firing kill callbacks or unlocking skipped coffers.
    for( const auto& key : m_optional )
    {
      auto fight = m_instance.getEncounter( key );
      fight->removePlayers();
      fight->removeBNpcs( true );
    }
    m_optional.clear();
    for( auto it = m_steps.begin(); it != target; ++it )
    {
      for( const auto& name : it->objects )
        if( auto object = m_instance.getEObjByName( name ) )
          object->setHidden( true );
      for( const auto& gate : it->open )
        openGate( gate );
      if( it->sequence )
        m_instance.setVar( 0, *it->sequence );
    }
    // The first pinch for the last blast is normally collected before Ire.
    m_instance.setVar( 2, start->firesand );
    m_step = target - m_steps.begin();
    m_checkpoint = start->position;
    m_instance.getEObjByName( "Shortcut" )->setHidden( false );
    beginStep();
    player.setRot( start->rotation );
    player.setPos( start->position, true, true );
    OfflineParty::resetDuty( player );
    return std::string( "Boss test started at " ) + start->key + ". Wipes return here. Normal rewards and duty credit apply.";
  }

  void Dungeon::updateGyges( uint64_t now )
  {
    auto fight = m_instance.getEncounter( "Gyges" );
    auto boss = fight->getBNpc( 2790304 );
    if( !boss || !boss->isAlive() )
      return;
    auto east = m_instance.getEObjByName( "unknown_3" );
    auto west = m_instance.getEObjByName( "unknown_4" );
    if( !east || !west )
      return;
    if( m_breach.bossId != boss->getId() )
    {
      m_breach = {};
      m_breach.bossId = boss->getId();
      for( auto wall : { east, west } )
      {
        wall->setHidden( false );
        wall->setAnimation( 1 );
        if( !wall->isCollisionEnabled() )
          wall->setCollisionEnabled( true );
      }
      for( auto layout : { 3445126u, 3445130u } )
        if( auto rock = fight->getBNpc( layout ) )
          rock->setHp( rock->getMaxHp() );
    }
    if( fight->getStatus() != Encounter::EncounterStatus::ACTIVE ||
        ( m_breach.nextStrike.empty() && boss->getHpPercent() > 80 ) )
      return;

    // Both rock4 assets have show, three successive impacts, two partial
    // damage states and a fully broken state in their shared-group slots.
    constexpr uint32_t servants[] = { 3632936, 3632937 };
    const auto release = []( const Entity::BNpcPtr& actor ) {
      actor->removeFlag( Entity::Immobile | Entity::TurningDisabled | Entity::AutoAttackDisabled );
      actor->setFlag( Entity::NoRoam );
      actor->setCanSwapTarget( true );
    };
    auto strike = [ & ]( const Entity::BNpcPtr& actor, uint32_t layout, uint32_t pathId,
                         const Entity::EventObjectPtr& wall ) {
      if( !actor || !actor->isAlive() || actor->getCurrentAction() )
        return;
      auto rock = fight->getBNpc( layout );
      if( !rock )
        rock = fight->spawnParticipant( layout );
      if( !rock )
        return;
      using PathFlags = AI::Controller::Controller::PathFlags;
      auto approachWall = [ & ]( PathFlags mode ) {
        if( auto controller = actor->getController() )
          controller->followServerPath( pathId, static_cast< PathFlags >( mode | PathFlags::PreserveCombat ) );
      };
      auto& [ due, slam ] = m_breach.nextStrike[ actor->getId() ];
      if( !due )
      {
        for( const auto& [ id, player ] : m_instance.getPlayers() )
          Network::Util::Packet::sendChat( *player, Common::ChatType::SystemMessage,
            actor == boss ? "Gyges the Great is attempting to break through the wall!" :
                            "A stone servant is attempting to break through the wall!" );
        actor->setCanSwapTarget( false );
        actor->setTargetId( rock->getId() );
        actor->setFlag( Entity::AutoAttackDisabled );
        actor->removeFlag( Entity::NoRoam );
        approachWall( PathFlags::IgnoreActorCollision );
        // A servant has to cross the entire arena before it can hit the far wall.
        due = now + 18000;
        return;
      }
      if( !actor->hasFlag( Entity::Immobile ) )
      {
        auto controller = actor->getController();
        if( !controller )
          return;
        if( Common::Util::distance( actor->getPos(), wall->getPos() ) > 8.f )
        {
          if( !controller->getPath().m_active || now >= due )
          {
            auto& path = controller->getPath();
            if( path.m_active && path.m_serverPathId == pathId )
              path.m_flags = static_cast< PathFlags >( PathFlags::IgnoreNavmesh | PathFlags::PreserveCombat );
            else
              approachWall( PathFlags::IgnoreNavmesh );
            due = now + 18000;
          }
          return;
        }
        auto& path = controller->getPath();
        path.m_active = false;
        path.m_currPointIndex = static_cast< uint32_t >( path.m_points.size() );
        actor->face( rock->getPos() );
        actor->sendPositionUpdate( now );
        actor->setFlag( Entity::NoRoam | Entity::Immobile | Entity::TurningDisabled );
        // Gyges swings twice before Grand Slam. Servants open with the cone.
        due = now + ( actor == boss ? 1000 : 4000 );
        slam = now + ( actor == boss ? 7000 : 1000 );
      }
      if( now < std::min( due, slam ) )
        return;

      if( actor->hasStatusEffectByFlag( Common::StatusEffectFlag::LockActions ) ||
          actor->hasStatusEffectByFlag( Common::StatusEffectFlag::LockControl ) )
        return;
      const bool grandSlam = slam <= due;
      if( grandSlam )
      {
        // The cone can also hit players standing in front of the attacker.
        if( !Common::Service< Manager::ActionMgr >::ref().handleTargetedAction( *actor, 989, actor->getId(), 0, 150 ) )
          return;
        slam = now + 10500;
      }
      else
      {
        // The solid wall can block direct targeting of its own boulder.
        playScriptedAction( m_instance, actor, actor->getAutoAttackId(), rock );
        due = now + 3000;
      }

      // The boulders ignore ordinary damage. Use typical archived hits and
      // share the western boulder's health across successive servants.
      const unsigned damage = actor == boss ? ( grandSlam ? 70u : 56u ) : ( grandSlam ? 30u : 20u );
      if( rock->getHp() > damage )
      {
        rock->setHp( rock->getHp() - damage );
        wall->setAnimation( rock->getHp() * 2 > rock->getMaxHp() ? 2 : 4 );
        return;
      }
      wall->setAnimation( 8 );
      wall->setCollisionEnabled( false );
      fight->removeBNpc( layout );
      m_instance.removeActor( rock );
      release( actor );
      if( wall == east )
        m_breach.eastBroken = true;
      else
        m_breach.westBroken = true;
    };

    if( !m_breach.eastBroken )
    {
      strike( boss, 3445126, 85001001, east );
      if( !m_breach.eastBroken )
        return;
    }
    // The two servant layouts are reusable slots. Before the second breach
    // both cross from the east. Afterwards both openings supply attackers.
    if( now >= m_breach.nextServant )
    {
      for( size_t i = 0; i < std::size( servants ); ++i )
      {
        const auto slot = ( m_breach.servants + i ) % std::size( servants );
        auto prior = fight->getBNpc( servants[ slot ] );
        if( prior && prior->isAlive() )
          continue;
        if( prior )
          m_breach.nextStrike.erase( prior->getId() );
        const auto crossing = m_instance.getServerPathPoints( 85001002 );
        if( crossing.empty() )
          return;
        const auto& westSpawn = crossing.back();
        auto add = fight->spawnParticipant( servants[ slot ], 0, 0, 0,
          m_breach.westBroken && slot == 1 ? &westSpawn : nullptr, 0.f, boss->hateListGetHighest() );
        if( add )
        {
          m_breach.servants = static_cast< unsigned >( slot + 1 );
          m_breach.nextServant = now + ( m_breach.westBroken ? 12000 : 24000 );
        }
        break;
      }
    }
    for( auto layout : servants )
    {
      auto add = fight->getBNpc( layout );
      if( !m_breach.westBroken )
        strike( add, 3445130, 85001002, west );
      if( m_breach.westBroken )
        break;
    }
    if( m_breach.westBroken )
    {
      m_breach.nextServant = std::min( m_breach.nextServant, now + 12000 );
      for( auto layout : servants )
        if( auto add = fight->getBNpc( layout ); add && add->isAlive() && !add->getCanSwapTarget() )
          release( add );
    }
  }

  void Dungeon::updateBlueFlames()
  {
    auto fight = m_instance.getEncounter( "Buso" );
    auto boss = fight->getBNpc( 4102193 );
    if( !boss )
      return;
    if( m_busoId != boss->getId() )
    {
      // Rebuild the three original fires only when a new attempt starts.
      if( m_busoId )
        for( size_t i = 0; i < BlueFlames.size(); ++i )
          m_instance.getEObjByName( BlueFlames[ i ] )->setHidden( i >= 3 );
      m_busoId = boss->getId();
      m_fallenHounds.clear();
    }
    constexpr std::array< uint32_t, 3 > hounds{ 4102196, 71001001, 71001002 };
    for( size_t i = 0; i < hounds.size(); ++i )
    {
      auto hound = fight->getBNpc( hounds[ i ] );
      if( hound && !hound->isAlive() && m_fallenHounds.insert( hound->getId() ).second )
      {
        auto fire = m_instance.getEObjByName( BlueFlames[ 3 + i ] );
        fire->setPos( hound->getPos(), true, false );
        fire->setHidden( false );
      }
    }
    const bool lit = std::any_of( BlueFlames.begin(), BlueFlames.end(), [&]( auto name ) {
      return !m_instance.getEObjByName( name )->getPermissionInvisibility();
    } );
    if( boss->isAlive() && lit && !boss->hasStatusEffect( DamageUp ) )
    {
      const std::vector< Action::StatusModifier > modifiers{ { Common::ParamModifier::DamageDealtPercent, 30 } };
      boss->addStatusEffect( StatusEffect::make_StatusEffect( DamageUp, boss, boss, 0, modifiers, 0, 3000 ) );
    }
    else if( !lit && boss->hasStatusEffect( DamageUp ) )
      boss->removeSingleStatusEffectById( DamageUp );
  }

  void Dungeon::updateBubbles( uint64_t now )
  {
    auto fight = m_instance.getEncounter( "ToxicTamlyn" );
    auto boss = fight->getBNpc( 4098729 );
    if( !boss || !boss->isAlive() || fight->getStatus() != Encounter::EncounterStatus::ACTIVE )
    {
      m_bubbleTimers.clear();
      return;
    }
    for( auto layout : { 4098752, 4098758, 71000902, 71000903, 71000904 } )
    {
      auto bubble = fight->getBNpc( layout );
      if( !bubble || !bubble->isAlive() )
        continue;
      const bool acid = layout == 4098758;
      auto timer = m_bubbleTimers.emplace( layout, now + ( acid ? 6000 : 12000 ) ).first;
      if( now < timer->second )
        continue;
      auto pos = bubble->getPos();
      fight->removeBNpc( layout );
      m_instance.removeActor( bubble );
      if( acid )
      {
        for( const auto& target : dungeonParty( m_instance ) )
        {
          auto member = target->getAsPlayer();
          if( !member || !member->isAlive() || !onPanel( member->getPos(), pos, 5.f ) )
            continue;
          member->takeDamage( 90 );
          if( member->isAlive() && !member->hasStatusEffect( 18 ) )
          {
            auto poison = StatusEffect::make_StatusEffect( 18, boss, member, 9000, 3000 );
            poison->registerTickEffect( Common::ParamModifier::TickDamage, 30 );
            member->addStatusEffect( poison );
          }
        }
      }
      else
      {
        for( auto jam : { 4098739, 71000901 } )
        {
          auto active = fight->getBNpc( jam );
          if( active && active->isAlive() )
            continue;
          fight->spawnParticipant( jam, 0, 0, 0, &pos, 0.f, boss->hateListGetHighest() );
          break;
        }
      }
    }
  }

  void Dungeon::movePatrolEye( uint64_t now )
  {
    auto& state = m_darkhold;
    auto& eye = state.patrol;
    if( !eye )
    {
      // The corridor Eye is a separate, non-aggressive layout. Its controller
      // already converted server path 4235920 into world coordinates.
      eye = m_instance.createBNpcFromLayoutIdNoPush( 4000401, 645000, Common::BNpcType::Enemy );
      if( !eye )
        return;
      eye->setEncounterHp( 645000 );
      auto controller = eye->getController();
      if( !controller || controller->getPath().m_serverPathId != 4235920 ||
          controller->getPath().m_points.size() < 2 )
      {
        Logger::error( "Missing All-seeing Eye patrol path 4235920" );
        eye.reset();
        return;
      }
      auto& path = controller->getPath();
      eye->setFlag( Entity::PassiveObject | Entity::StayAlive );
      eye->setInvincibilityType( Common::InvincibilityIgnoreDamage );
      eye->setPos( path.m_points.back(), false );
      path.m_currPointIndex = static_cast< uint32_t >( path.m_points.size() - 1 );
      path.m_isReversePath = true;
      path.advancePoint();
      state.movedAt = now;
      state.pulseAt = now + 8000;
      m_instance.pushActor( eye );
    }

    // Follow the authored 3D path in both directions. The normal roaming
    // controller would break off to chase the tank after a hit in the light.
    auto& path = eye->getController()->getPath();
    auto pos = eye->getPos();
    float remaining = now > state.movedAt ? eye->getWalkSpeed() * ( now - state.movedAt ) / 1000.f : 0.f;
    state.movedAt = now;
    size_t stationary = 0;
    while( remaining > 0.f && path.m_active )
    {
      const auto target = path.m_targetPos;
      const auto delta = target - pos;
      const float distance = Common::Util::distance( pos, target );
      eye->setRot( std::atan2( delta.x, delta.z ) );
      if( distance > remaining )
      {
        pos = pos + delta * ( remaining / distance );
        break;
      }
      pos = target;
      remaining -= distance;
      // Bound repeated points even if a custom patrol has zero length.
      if( distance > 0.f )
        stationary = 0;
      else if( ++stationary >= path.m_points.size() )
        break;
      path.advancePoint();
    }
    eye->setPos( pos );
    eye->sendPositionUpdate( now );
  }

  Entity::EventObjectPtr Dungeon::cleansingFruit( Entity::Player& player ) const
  {
    if( !m_valeStatus || !player.isAlive() )
      return {};
    auto stacks = player.getStatusEffectById( m_valeStatus );
    if( !stacks || stacks->getParam() < 2 )
      return {};
    Entity::EventObjectPtr nearest;
    float distance = 45.f;
    for( const auto& fruit : m_fruit )
    {
      if( fruit.status != m_valeStatus || fruit.readyAt )
        continue;
      const auto d = Common::Util::distance( player.getPos(), fruit.object->getPos() );
      if( d < distance )
      {
        if( auto nav = m_instance.getNaviProvider(); d > 3.5f && nav && nav->hasNaviMesh() &&
            !nav->isPointReachable( player.getPos(), fruit.object->getPos() ) )
          continue;
        nearest = fruit.object;
        distance = d;
      }
    }
    return nearest;
  }

  void Dungeon::eatFruit( Entity::Player& player, Entity::EventObject& object )
  {
    if( !m_valeStatus || !player.hasStatusEffect( m_valeStatus ) ||
        Common::Util::distance( player.getPos(), object.getPos() ) > 3.5f )
      return;
    for( auto& fruit : m_fruit )
      if( fruit.object.get() == &object && fruit.status == m_valeStatus && !fruit.readyAt )
      {
        player.removeSingleStatusEffectById( m_valeStatus );
        fruit.readyAt = m_tickCount + 35000;
        object.setHidden( true );
        return;
      }
  }

  void Dungeon::updateValePods()
  {
    for( auto it = m_valePods.begin(); it != m_valePods.end(); )
    {
      auto& pod = it->fruit;
      if( !pod->isAlive() )
      {
        it = m_valePods.erase( it );
        continue;
      }
      Entity::PlayerPtr target;
      for( const auto& [ id, player ] : m_instance.getPlayers() )
        if( player->isAlive() && Common::Util::distance( player->getPos(), pod->getPos() ) < 12.f )
        {
          target = player;
          break;
        }
      if( !it->cast && target )
      {
        auto& actions = Common::Service< Manager::ActionMgr >::ref();
        if( actions.handleTargetedAction( *pod, 1040, pod->getId(), 0 ) )
          it->cast = pod->getCurrentAction();
      }
      if( !it->cast || pod->getCurrentAction() == it->cast )
      {
        ++it;
        continue;
      }
      if( !it->cast->isInterrupted() && !it->cast->getCastTimeRest() )
      {
        const auto layout = pod->getLayoutId() == 4249496 ? 4249491 : 4249492;
        if( auto seed = m_instance.createBNpcFromLayoutIdNoPush( layout, 1618, Common::Enemy ) )
        {
          seed->setEncounterHp( 1618 );
          seed->setPos( pod->getPos(), false );
          m_instance.removeActor( pod );
          m_instance.pushActor( seed );
          if( target )
            seed->aggro( target );
        }
      }
      it = m_valePods.erase( it );
    }
  }

  void Dungeon::updateVale( const std::string& key, uint64_t now )
  {
    if( key != "Locksmith" && key != "MiserSMistress" )
      return;
    auto fight = m_instance.getEncounter( key );
    const bool last = key == "MiserSMistress";
    auto boss = fight->getBNpc( last ? 3748961 : 4021158 );
    if( fight->getStatus() != Encounter::EncounterStatus::ACTIVE || !boss || !boss->isAlive() )
    {
      if( m_valeStatus )
      {
        for( const auto& actor : dungeonParty( m_instance ) )
          if( auto player = actor->getAsPlayer() )
            player->removeSingleStatusEffectById( m_valeStatus );
        for( auto& fruit : m_fruit )
        {
          fruit.object->setHidden( true );
          fruit.readyAt = 0;
        }
        m_valeStatus = 0;
        m_sow.reset();
        m_sowAt = 0;
        m_germinating.clear();
      }
      return;
    }
    const uint32_t status = last ? 303 : 302;
    for( auto& fruit : m_fruit )
      if( fruit.status == status && ( !m_valeStatus || ( fruit.readyAt && now >= fruit.readyAt ) ) )
      {
        fruit.object->setHidden( false );
        fruit.readyAt = 0;
      }
    m_valeStatus = status;
    for( const auto& actor : dungeonParty( m_instance ) )
      if( auto player = actor->getAsPlayer(); player && OfflineParty::isCompanion( player->getId() ) )
        if( auto fruit = cleansingFruit( *player ) )
          eatFruit( *player, *fruit );

    if( !last )
      return;
    auto cast = boss->getCurrentAction();
    if( cast && cast->getId() == 1081 && cast != m_sow )
    {
      m_sow = cast;
      m_sowAt = now + 9000;
    }
    if( m_sow && now >= m_sowAt && cast != m_sow )
    {
      if( !m_sow->isInterrupted() && !m_sow->getCastTimeRest() )
      {
        Encounter::TimepointDataBNpcSpawner wave{};
        wave.m_layoutId = 4030329;
        wave.m_count = wave.m_maxCount = 5;
        auto pos = boss->getPos();
        for( unsigned i = 0; i < wave.m_count; ++i )
        {
          const auto angle = 6.2831853f * i / wave.m_count;
          wave.m_positions.push_back( { pos.x + 4.f * std::sin( angle ), pos.y, pos.z + 4.f * std::cos( angle ) } );
        }
        std::vector< Entity::BNpcPtr > created;
        fight->spawnWave( boss, wave, &created );
        auto& actions = Common::Service< Manager::ActionMgr >::ref();
        for( auto& fruit : created )
          if( actions.handleTargetedAction( *fruit, 1040, fruit->getId(), 0 ) && fruit->getCurrentAction() )
            m_germinating.push_back( { fruit, fruit->getCurrentAction() } );
      }
      m_sow.reset();
    }
    for( auto it = m_germinating.begin(); it != m_germinating.end(); )
    {
      auto& fruit = it->fruit;
      if( fruit->isAlive() && fruit->getCurrentAction() == it->cast )
      {
        ++it;
        continue;
      }
      if( fruit->isAlive() && !it->cast->isInterrupted() && !it->cast->getCastTimeRest() )
      {
        const auto pos = fruit->getPos();
        fruit->takeDamage( fruit->getHp(), false );
        Encounter::TimepointDataBNpcSpawner wave{};
        wave.m_layoutId = 4030332;
        wave.m_count = 1;
        wave.m_maxCount = 20;
        wave.m_positions.assign( wave.m_maxCount, { pos.x, pos.y, pos.z } );
        fight->spawnWave( boss, wave );
      }
      it = m_germinating.erase( it );
    }
  }

  void Dungeon::updateDarkhold( uint64_t now )
  {
    using Encounter::EncounterStatus;
    auto fight = m_instance.getEncounter( "AllSeeingEye" );
    auto boss = fight->getBNpc( 70001301 );
    auto& state = m_darkhold;
    const bool cleared = fight->getStatus() == EncounterStatus::SUCCESS;
    const bool active = boss && boss->isAlive() && fight->getStatus() == EncounterStatus::ACTIVE;
    if( !boss && !cleared && m_instance.getState() == InstanceContentState::DutyInProgress )
      movePatrolEye( now );
    else if( state.patrol )
    {
      state.patrol->removeSingleStatusEffectById( 325 );
      m_instance.removeActor( state.patrol );
      state.patrol.reset();
    }

    m_partyDestination.reset();
    const auto previous = state.light;
    if( !active )
    {
      // Victory relights all four crystals, including the transporter.
      state.light = cleared ? std::size( crystalCenters ) : firstRoomLight;
      state.changeAt = 0;
      state.warned = false;
    }
    else
    {
      // The first dimming warning comes about 56 seconds after the pull.
      // Subsequent lights last about a minute, even at unchanged HP.
      if( !state.changeAt )
        state.changeAt = now + 68000;
      if( now >= state.changeAt )
      {
        if( ++state.light == std::size( crystalCenters ) )
          state.light = firstRoomLight;
        state.changeAt = now + 62000;
        state.warned = false;
      }
      if( !state.warned && now + 12000 >= state.changeAt )
      {
        for( const auto& [ id, player ] : m_instance.getPlayers() )
          m_instance.sendEventLogMessage( *player, m_instance, 2127 );
        state.warned = true;
      }
      m_partyDestination = crystalCenters[ state.light ];
    }
    if( previous != state.light )
      for( unsigned i = firstRoomLight; i < std::size( crystalCenters ); ++i )
        if( cleared || previous == i || state.light == i )
          setCrystal( m_instance, i, cleared || state.light == i );

    auto lightAt = [&]( const Common::Vector3& pos ) -> const Common::Vector3* {
      for( unsigned i = 0; i < std::size( crystalCenters ); ++i )
        if( ( cleared || i < firstRoomLight || i == state.light ) && onPanel( pos, crystalCenters[ i ], veilRadius ) )
          return &crystalCenters[ i ];
      return nullptr;
    };
    for( const auto& actor : dungeonParty( m_instance ) )
    {
      auto player = actor->getAsPlayer();
      if( !player )
        continue;
      auto light = player->isAlive() ? lightAt( player->getPos() ) : nullptr;
      if( light && !player->hasStatusEffect( 322 ) )
      {
        auto veil = StatusEffect::make_StatusEffect( 322, player, player, 9999000, 3000 );
        // Crystal Veil grants mitigation without rooting or silencing the party.
        veil->setFlag( static_cast< uint32_t >( Common::StatusEffectFlag::BuffCategory ) |
                       static_cast< uint32_t >( Common::StatusEffectFlag::RemoveOnDeath ) );
        veil->setModifier( Common::ParamModifier::DamageTakenPercent, -80 );
        player->addStatusEffect( veil );
      }
      else if( !light && player->hasStatusEffect( 322 ) )
        player->removeSingleStatusEffectById( 322 );
      if( state.patrol && light && !OfflineParty::isCompanion( player->getId() ) )
        m_partyDestination = *light;
    }

    auto eye = boss ? boss : state.patrol;
    if( !eye || !eye->isAlive() || cleared )
      return;
    const bool lit = lightAt( eye->getPos() ) != nullptr;
    const bool wasLit = eye->getInvincibilityType() != Common::InvincibilityIgnoreDamage;
    if( !lit && !eye->hasStatusEffect( 325 ) )
    {
      auto immunity = StatusEffect::make_StatusEffect( 325, eye, eye, 9999000, 3000 );
      // Both Eyes cast while invulnerable. Only the room boss needs to chase.
      auto locks = static_cast< uint32_t >( Common::StatusEffectFlag::LockActions );
      if( boss )
        locks |= static_cast< uint32_t >( Common::StatusEffectFlag::LockMovement );
      immunity->setFlag( immunity->getFlag() & ~locks );
      eye->addStatusEffect( immunity );
    }
    else if( lit && eye->hasStatusEffect( 325 ) )
      eye->removeSingleStatusEffectById( 325 );
    // Removing status 325 clears invincibility. Protect the patrol's last
    // HP afterwards so a corridor hit cannot complete the boss encounter.
    eye->setInvincibilityType( !lit ? Common::InvincibilityIgnoreDamage :
                               boss ? Common::InvincibilityNone : Common::InvincibilityStayAlive );
    if( lit != wasLit )
      for( const auto& [ id, player ] : m_instance.getPlayers() )
        if( boss || Common::Util::distance( player->getPos(), eye->getPos() ) < 50.f )
          m_instance.sendEventLogMessage( *player, m_instance, lit ? 2087 : 2088, { eye->getBNpcNameId() } );

    if( state.patrol && now >= state.pulseAt )
    {
      Common::Service< Manager::ActionMgr >::ref().handleTargetedAction( *eye, 1114, eye->getId(), 0, 1001 );
      state.pulseAt = now + 10000;
    }
  }

  void Dungeon::updateTerminals( uint64_t now )
  {
    if( m_step >= m_steps.size() || m_instance.getState() != InstanceContentState::DutyInProgress )
    {
      for( const auto& entry : m_terminalDeadlines )
        if( auto terminal = m_instance.getEObjByName( entry.first ) )
          setTerminal( *terminal, 3 );
      m_terminalDeadlines.clear();
      return;
    }
    auto notify = [&]( uint32_t message, const Entity::EventObject& terminal ) {
      for( const auto& [ id, player ] : m_instance.getPlayers() )
        if( player && m_instance.isPlayerBound( id ) )
          m_instance.sendEventLogMessage( *player, m_instance, message, { terminal.getBaseId() } );
    };
    for( const std::string name : darkholdTerminals )
    {
      auto terminal = m_instance.getEObjByName( name );
      if( !terminal )
        continue;
      if( !isCurrentObjective( name ) )
      {
        if( m_terminalDeadlines.erase( name ) )
          setTerminal( *terminal, 3 );
        continue;
      }
      const bool cell = name == "MagitekterminalI";
      const bool hall = name == "MagitekterminalIII" || name == "MagitekterminalIV";
      auto& hinted = cell ? m_darkhold.cellHint : hall ? m_darkhold.hallHint : m_darkhold.holdHint;
      bool occupied = false;
      for( const auto& [ id, player ] : m_instance.getPlayers() )
      {
        if( !player || !player->isAlive() || !m_instance.isPlayerBound( id ) ||
            player->getTerritoryId() != m_instance.getGuId() )
          continue;
        if( !hinted && Common::Util::distance( player->getPos(), terminal->getPos() ) <= 24.f )
        {
          Manager::PlayerMgr::sendServerNotice( *player, cell ?
            "Stand in the blue circle to open the optional cell." : hall ?
            "Stand in both blue circles, III and IV, to open the Grand Hall gate. You can do them one at a time." :
            "Stand in both blue circles, VIII and IX, to deactivate the magitek field. You can do them one at a time." );
          hinted = true;
        }
        if( !onPanel( player->getPos(), terminal->getPos(), 3.5f ) )
          continue;
        occupied = true;
        break;
      }
      if( !occupied )
      {
        if( m_terminalDeadlines.erase( name ) )
        {
          setTerminal( *terminal, 3 );
          notify( 2080, *terminal );
        }
        continue;
      }
      auto [ it, started ] = m_terminalDeadlines.emplace( name, now + 10000 );
      if( started )
      {
        // vf_bg_on pulses over the idle blue ring. vf_tarmn2_on (12)
        // actually extinguishes the ring within a second on the 3.3 client.
        terminal->setState( 18 );
        notify( 2079, *terminal );
      }
      if( now < it->second )
        continue;
      terminal->setState( 28 ); // vf_bg_of
      m_terminalDeadlines.erase( it );
      setTerminal( *terminal, 4 ); // vf_tarmn1_of
      terminal->setHidden( true );
      notify( 2086, *terminal );
      if( cell )
        openGate( "CellGate" );
      else
      {
        m_used.insert( name );
        if( m_used.size() != m_steps[ m_step ].objects.size() )
          continue;
        if( !hall )
          m_instance.getEObjByName( "HoldGate" )->setAnimation( 2 );
        finishStep();
      }
      notify( 2084, *terminal );
      return;
    }
  }

  void Dungeon::updateWestwind( uint64_t now )
  {
    using Phase = Westwind::Phase;
    auto& state = m_westwind;
    auto fight = m_instance.getEncounter( "Rhitahtyn" );
    auto boss = fight->getBNpc( 4267191 );
    auto speak = [&]( uint32_t row ) {
      for( const auto& [ id, player ] : m_instance.getPlayers() )
        Manager::PlayerMgr::sendBattleTalk( *player, row, m_instance.getDirectorId(), 2, 2160, boss->getId(), 4000 );
    };
    const bool active = boss && boss->isAlive() && fight->getStatus() == Encounter::EncounterStatus::ACTIVE;
    if( !active || state.bossId != boss->getId() )
    {
      for( const auto& fire : state.fires )
        m_instance.removeActor( fire.actor );
      state = {};
      if( !active )
        return;
      state.bossId = boss->getId();
      state.due = now + 2000;
      speak( 3600 );
    }

    const auto hp = boss->getHp() * 100;
    const auto maxHp = boss->getMaxHp();
    const auto phase = hp <= 40 * maxHp ? Phase::Missiles : hp <= 60 * maxHp ? Phase::Reinforcements :
                       hp <= 80 * maxHp ? Phase::Shields : Phase::Opening;
    if( phase > state.phase )
    {
      if( state.phase < Phase::Reinforcements && phase >= Phase::Reinforcements )
        state.addsAt = now + 7700;
      if( phase == Phase::Shields || phase == Phase::Missiles )
        speak( phase == Phase::Shields ? 3601 : 3602 );
      state.phase = phase;
      state.step = 0;
      // The final phase has a pause before Shrapnel Shell. The gate
      // reinforcements keep their own timer even on a burst pull.
      state.due = now + ( phase == Phase::Missiles ? 15000 : 0 );
    }

    auto tank = boss->hateListGetHighest();
    if( state.addsAt && now >= state.addsAt && tank )
    {
      for( auto layout : { 4267197u, 4267200u } )
        fight->spawnParticipant( layout, 0, 0, 0, nullptr, 0.f, tank );
      state.addsAt = 0;
    }

    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    if( state.strikeAt && now >= state.strikeAt )
    {
      // The ground cast belongs to the gimmick actor. Rhitahtyn can move
      // and use Winds of Tartarus while the missile circle is visible.
      auto helper = fight->getBNpc( 4267205 );
      if( helper )
        helper->warpTo( state.strikePos );
      else
        helper = fight->spawnParticipant( 4267205, 0, 0, 0, &state.strikePos );
      if( helper )
        actions.handleTargetedAction( *helper, 1144, helper->getId(), 0, 560 );
      state.strikeAt = 0;
    }

    while( !state.fires.empty() && now >= state.fires.front().expires )
    {
      m_instance.removeActor( state.fires.front().actor );
      state.fires.pop_front();
    }
    if( state.fireAt && now >= state.fireAt )
    {
      auto fire = std::make_shared< Entity::AreaObject >( m_instance.getNextActorId(), 1142, 45, 196,
                                                         4.f, boss, state.firePos );
      m_instance.pushActor( fire );
      if( state.fires.empty() )
        state.pulseAt = now + 3000;
      state.fires.push_back( { fire, now + 18000 } );
      state.fireAt = 0;
    }
    if( !state.fires.empty() && now >= state.pulseAt )
    {
      state.pulseAt = now + 3000;
      for( const auto& actor : dungeonParty( m_instance ) )
        if( auto member = actor->getAsPlayer(); member && member->isAlive() &&
            std::any_of( state.fires.begin(), state.fires.end(), [&]( const auto& fire ) {
              return onPanel( member->getPos(), fire.actor->getPos(), 4.f );
            } ) )
          member->takeDamage( 45, true, boss->getId(), true );
    }

    if( !tank || now < state.due || boss->getCurrentAction() )
      return;

    // Delays run from one action to the next. Both HP transitions at
    // 80% and 60% restart the Skewer, Shell, Winds, Firebomb sequence.
    struct Step { uint16_t action, delay, potency; };
    static constexpr Step opening[] = {
      { 1137, 8400, 140 }, { 1137, 8400, 140 }, { 1137, 5400, 140 }, { 1139, 5400, 170 }
    };
    static constexpr Step shields[] = {
      { 1137, 4400, 140 }, { 1140, 4600, 150 }, { 1138, 4500, 145 }, { 1142, 3700, 110 },
      { 1137, 4700, 140 }, { 1141, 4300, 160 }, { 1138, 4500, 145 }, { 1142, 3700, 110 }
    };
    static constexpr Step missiles[] = {
      { 1140, 4900, 150 }, { 1142, 1000, 110 }, { 1143, 3500, 0 }, { 1138, 6400, 145 },
      { 1141, 4900, 160 }, { 1142, 4400, 110 }, { 1138, 7300, 145 }
    };
    auto next = [&]() -> Step {
      switch( state.phase )
      {
        case Phase::Opening: return opening[ state.step % std::size( opening ) ];
        case Phase::Missiles: return missiles[ state.step % std::size( missiles ) ];
        default: return shields[ state.step % std::size( shields ) ];
      }
    };
    const auto step = next();
    // The targeted NPC action path does not check melee reach. Skip a
    // distant Skewer without stopping the later ranged attacks.
    const bool outOfReach = step.action == 1137 &&
      Common::Util::distance( boss->getPos(), tank->getPos() ) > 3.f + boss->getRadius() + tank->getRadius();
    if( step.action == 1143 )
    {
      if( !m_instance.getPlayers().empty() )
        m_instance.sendEventLogMessage( *m_instance.getPlayers().begin()->second, m_instance, 2176, { boss->getBNpcNameId() } );
      playScriptedAction( m_instance, boss, 1143, boss );
      state.strikePos = boss->getPos();
      state.strikeAt = now + 2500;
    }
    else if( !outOfReach )
    {
      auto target = tank;
      if( step.action == 1141 || step.action == 1142 )
      {
        std::vector< Entity::PlayerPtr > party;
        for( const auto& actor : dungeonParty( m_instance ) )
          if( auto player = actor->getAsPlayer(); player && player->isAlive() && fight->isPositionInside( player->getPos() ) )
            party.push_back( player );
        if( !party.empty() )
        {
          auto& rng = Common::Service< Common::Random::RNGMgr >::ref();
          target = party[ rng.getRandGenerator< int >( 0, static_cast< int >( party.size() ) - 1 ).next() ];
        }
      }
      if( step.action == 1139 || step.action == 1140 )
      {
        const auto dir = tank->getPos() - boss->getPos();
        boss->setRot( std::atan2( dir.x, dir.z ) );
      }
      const bool self = step.action >= 1138 && step.action <= 1140;
      if( !actions.handleTargetedAction( *boss, step.action, self ? boss->getId() : target->getId(), 0, step.potency ) )
        return;
      if( step.action == 1142 )
      {
        state.firePos = target->getPos();
        state.fireAt = now + Action::integrityDelayMs( true, 1142 );
      }
    }
    ++state.step;
    state.due = now + step.delay;
  }

  void Dungeon::clearStandards()
  {
    for( auto& standard : m_standards.actors )
      if( standard )
      {
        m_instance.removeActor( standard );
        standard.reset();
      }
  }

  namespace
  {
    void standardStatus( const Entity::CharaPtr& boss, const Entity::CharaPtr& target, unsigned id )
    {
      const auto prior = target->getStatusEffectById( id );
      if( prior && prior->getSrcActorId() != boss->getId() )
        return;
      unsigned stacks = 1;
      if( prior )
      {
        if( id == 621 )
          stacks = std::min( 5u, 1u + prior->getParam() );
        target->removeStatusEffectById( { id } );
      }
      auto status = StatusEffect::make_StatusEffect( id, boss, target, id == 439 ? 12000 : 35000, 3000 );
      if( id == 61 )
        status->setModifier( Common::ParamModifier::DamageDealtPercent, 30 );
      if( id == 621 )
        status->setParam( stacks );
      if( id == 14 )
        status->setParam( 40 );
      target->addStatusEffect( status );
    }
  }

  void Dungeon::slithyAction( uint32_t action, Entity::CharaPtr caster, Entity::CharaPtr target )
  {
    auto fight = m_instance.getEncounter( "SlithyZoloolJa" );
    if( !fight || fight->getStatus() != Encounter::EncounterStatus::ACTIVE ||
        !caster || !caster->isAlive() || fight->getBNpc( 70003019 ) != caster )
      return;
    if( action == 3219 )
    {
      if( target && target->isPlayer() && target->isAlive() && target->getTerritoryId() == m_instance.getGuId() &&
          fight->isPositionInside( target->getPos() ) )
      {
        standardStatus( caster, target, 439 );
        m_standards.recipients.emplace_back( target );
      }
      return;
    }
    if( action == 3221 )
    {
      for( size_t i = 0; i < m_standards.actors.size(); ++i )
        if( m_standards.actors[ i ] && m_standards.effects[ i ] == 61 )
          standardStatus( caster, caster, 61 );
      clearStandards();
      return;
    }
    if( action != 3220 )
      return;
    clearStandards();
    // Stable cardinal slots let the party learn the shuffled effects for this pull.
    const std::array< Common::Vector3, 4 > offset{
      Common::Vector3{ 0, 0, -9 }, { 9, 0, 0 }, { 0, 0, 9 }, { -9, 0, 0 }
    };
    for( size_t i = 0; i < offset.size(); ++i )
    {
      // Reuse the standard's model without registering a Manxome objective.
      Encounter::EncounterBNpc proto{};
      proto.layoutId = 70003029;
      proto.type = Common::BNpcType::Enemy;
      proto.baseId = 3535;
      proto.nameId = 3096;
      proto.hp = 1;
      auto actor = m_instance.createEncounterBNpc( proto, 0, caster->getLevel(), fight->getArenaCenter() + offset[ i ] );
      if( !actor )
      {
        clearStandards();
        return;
      }
      actor->resetFlags( Entity::Untargetable | Entity::PassiveObject | Entity::Immobile |
                         Entity::NoRoam | Entity::AutoAttackDisabled );
      m_instance.pushActor( actor );
      m_standards.actors[ i ] = actor;
    }
  }

  void Dungeon::updateStandards()
  {
    auto fight = m_instance.getEncounter( "SlithyZoloolJa" );
    auto boss = fight ? fight->getBNpc( 70003019 ) : nullptr;
    const bool active = boss && boss->isAlive() && fight->getStatus() == Encounter::EncounterStatus::ACTIVE;
    if( !active || boss->getId() != m_standards.bossId )
    {
      clearStandards();
      for( auto& weak : m_standards.recipients )
        if( auto member = weak.lock() )
          for( auto id : m_standards.effects )
            if( auto status = member->getStatusEffectById( id ); status && status->getSrcActorId() == m_standards.bossId )
              member->removeStatusEffectById( { id } );
      m_standards = {};
      if( !active )
        return;
      m_standards.bossId = boss->getId();
      auto& rng = Common::Service< Common::Random::RNGMgr >::ref();
      for( int i = 3; i > 0; --i )
        std::swap( m_standards.effects[ i ], m_standards.effects[ rng.getRandGenerator< int >( 0, i ).next() ] );
    }
    if( std::none_of( m_standards.actors.begin(), m_standards.actors.end(), []( const auto& a ){ return !!a; } ) )
      return;
    const auto party = dungeonParty( m_instance );
    for( size_t i = 0; i < m_standards.actors.size(); ++i )
    {
      auto& flag = m_standards.actors[ i ];
      if( !flag )
        continue;
      for( const auto& member : party )
      {
        auto player = member->getAsPlayer();
        if( !player || !player->isAlive() || player->getTerritoryId() != m_instance.getGuId() ||
            Common::Util::distance( player->getPos(), flag->getPos() ) > 2.5f )
          continue;
        const unsigned effect = m_standards.effects[ i ];
        if( auto toad = player->getStatusEffectById( 439 ); effect == 439 && toad && toad->getSrcActorId() == boss->getId() )
          player->removeStatusEffectById( { 439 } );
        else
          standardStatus( boss, player, effect );
        m_standards.recipients.emplace_back( player );
        m_instance.removeActor( flag );
        flag.reset();
        break;
      }
    }
  }

  void Dungeon::updateFerdiad( uint64_t now )
  {
    auto fight = m_instance.getEncounter( "Ferdiad" );
    auto boss = fight ? fight->getBNpc( 70002926 ) : nullptr;
    auto clearRing = [ & ] {
      if( m_card.ring )
        m_instance.removeActor( m_card.ring );
      m_card.ring.reset();
      m_card.ringSize = 0;
    };
    const bool active = boss && boss->isAlive() && fight->getStatus() == Encounter::EncounterStatus::ACTIVE;
    if( !active || m_card.bossId != boss->getId() )
    {
      clearRing();
      m_card = {};
      if( !active )
        return;
      m_card.bossId = boss->getId();
    }
    auto alive = [ & ]( uint32_t layout ) {
      auto add = fight->getBNpc( layout );
      return add && add->isAlive();
    };
    const bool jesters = alive( 70002927 ) || alive( 70002928 ) || alive( 70002929 );
    const bool troubadour = alive( 70002932 );
    const auto center = fight->getArenaCenter();
    if( !m_card.start )
    {
      const unsigned wave = troubadour ? 2 : jesters ? 1 : 0;
      if( wave <= m_card.wave )
        return;
      m_card.wave = wave;
      m_card.start = now;
      m_card.radius = 2.f;
      m_card.frozen = false;
      boss->setPos( center, true, true );
      Action::Action cast( boss, 3183, 0 );
      cast.setTargetId( boss->getId() );
      cast.setPos( center );
      if( cast.init() )
      {
        using namespace Network::Packets::WorldPackets::Server;
        auto packet = std::make_shared< ActorCastPacket >( cast );
        Common::Service< WorldServer >::ref().queueForPlayers( boss->getInRangePlayerIds(), packet );
      }
    }

    // Action 3183 lasts 24s. Killing the protectors freezes the radius, not the clock.
    constexpr uint64_t Duration = 24000;
    const auto elapsed = now > m_card.start ? now - m_card.start : 0;
    if( !m_card.frozen )
    {
      if( m_card.wave == 1 ? jesters : troubadour )
        m_card.radius = std::min( 30.f, 2.f + 28.f * static_cast< float >( elapsed ) / Duration );
      else
        m_card.frozen = true;
    }
    if( elapsed < Duration )
    {
      const auto size = static_cast< unsigned >( m_card.radius );
      if( size != m_card.ringSize )
      {
        clearRing();
        m_card.ringSize = size;
        m_card.ring = std::make_shared< Entity::AreaObject >( m_instance.getNextActorId(), 3183, 0, 217,
                                                           m_card.radius, boss, center );
        m_instance.pushActor( m_card.ring );
      }
      return;
    }
    clearRing();
    Action::ActionResultBuilder burst( boss, 3183, 0.f, m_instance.getNextActionResultId(), 0 );
    burst.setMainTarget( boss->getId() );
    burst.setCastPosition( center, boss->getRotUInt16() );
    std::vector< Entity::CharaPtr > hits;
    for( const auto& actor : dungeonParty( m_instance ) )
      if( auto player = actor->getAsPlayer(); player && player->isAlive() &&
          player->getTerritoryId() == m_instance.getGuId() && fight->isPositionInside( player->getPos() ) &&
          Common::Util::distance( player->getPos(), center ) <= m_card.radius )
      {
        hits.push_back( player );
        burst.fixedDamage( hits.back(), 8000 );
      }
    burst.sendActionResults( hits );
    m_card.start = 0;
    m_card.radius = 0.f;
  }

  void Dungeon::ultimaAirships( unsigned wave, uint8_t timeline, Entity::BNpcPtr boss )
  {
    constexpr uint32_t ImpactDamage = 4000, MinDamage = 100;
    constexpr float MaxDistance = 16.f;
    std::array< const char*, 4 > names{};
    unsigned count = 0;
    if( wave == 1 )
    {
      names[ 0 ] = "unknown_0";
      names[ 1 ] = "unknown_1";
      count = 2;
    }
    else if( wave == 2 )
    {
      names = { "unknown_2", "unknown_3", "unknown_4", "unknown_5" };
      count = 4;
    }
    std::vector< Entity::EventObjectPtr > ships;
    for( unsigned i = 0; i < count; ++i )
    {
      auto ship = m_instance.getEObjByName( names[ i ] );
      if( !ship )
        continue;
      // shp18b.sgb has a 450-frame fall. Its explosion is a separate
      // animation, played on the landed model before crash removes it.
      if( timeline == 26 )
        ship->setAnimation( timeline );
      else
      {
        if( timeline == 16 || timeline == 17 )
          ship->setAnimation( 0 );
        ship->setState( timeline );
      }
      ships.push_back( ship );
    }
    if( timeline == 17 )
      return;
    auto fight = m_instance.getEncounter( "UltimaWeapon" );
    if( !fight )
      return;
    auto party = dungeonParty( m_instance );
    auto living = [ & ] {
      std::vector< Entity::PlayerPtr > players;
      for( const auto& actor : party )
        if( auto player = actor->getAsPlayer(); player && player->isAlive() &&
            player->getTerritoryId() == m_instance.getGuId() && fight->isPositionInside( player->getPos() ) )
          players.push_back( player );
      return players;
    };
    if( timeline == 15 )
    {
      const char* message = wave == 1 ? "Airships incoming! Move to the north or south edge." :
                                        "Airships incoming! Move to the center.";
      for( const auto& player : living() )
        Manager::PlayerMgr::sendServerNotice( *player, message );
      return;
    }
    if( timeline != 26 || !boss )
      return;
    const auto targets = living();
    for( const auto& ship : ships )
    {
      Action::ActionResultBuilder fire( boss, 1515, 0.f, m_instance.getNextActionResultId(), 0 );
      fire.setCastPosition( ship->getPos(), ship->getRotUInt16() );
      fire.setMainTarget( boss->getId() );
      std::vector< Entity::CharaPtr > hits;
      for( const auto& player : targets )
      {
        const float dx = player->getPos().x - ship->getPos().x;
        const float dz = player->getPos().z - ship->getPos().z;
        const float distance = std::sqrt( dx * dx + dz * dz );
        const float scale = std::min( distance, MaxDistance ) / MaxDistance;
        hits.push_back( player );
        fire.fixedDamage( hits.back(), static_cast< uint32_t >( ImpactDamage - ( ImpactDamage - MinDamage ) * scale ) );
      }
      fire.sendActionResults( hits );
    }
  }

  void Dungeon::updateUltima( uint64_t now )
  {
    constexpr uint32_t OrbLayout = 4391951;
    constexpr uint64_t NoticeMs = 3000, TravelMs = 14000;
    constexpr float StartRadius = 16.f, ContactRadius = 1.5f, ShareRadius = 5.f;
    constexpr uint32_t ShareDamage = 3600;
    auto fight = m_instance.getEncounter( "UltimaWeapon" );
    auto boss = fight ? fight->getBNpc( 4391946 ) : nullptr;
    auto& state = m_ultima;
    auto cleanup = [ & ] {
      for( auto& orb : state.orbs )
        if( orb )
        {
          m_instance.removeActor( orb );
          orb.reset();
        }
      state.consumed = {};
    };
    const bool active = boss && boss->isAlive() && fight->getStatus() == Encounter::EncounterStatus::ACTIVE;
    if( !active || state.bossId != boss->getId() )
    {
      if( state.phase != Ultima::Phase::Orbs && state.phase != Ultima::Phase::Approach )
        ultimaAirships( state.wave, 17, nullptr );
      cleanup();
      state = {};
      if( !active )
        return;
      state.bossId = boss->getId();
    }
    if( state.done )
      return;
    auto pairMs = [ & ]( unsigned wave, unsigned pair ) -> uint64_t {
      if( wave == 1 )
        return TravelMs;
      if( wave == 2 )
        return pair == 0 ? 6000 : TravelMs;
      return 8000;
    };
    auto spawnWave = [ & ]( const Common::Vector3& center ) -> bool {
      state.orbs = {};
      state.consumed = {};
      const unsigned count = state.pairCount * 2;
      auto setPair = [ & ]( unsigned pair, Common::Vector3 a, Common::Vector3 b ) {
        state.from[ pair * 2 ] = state.pos[ pair * 2 ] = a;
        state.from[ pair * 2 + 1 ] = state.pos[ pair * 2 + 1 ] = b;
      };
      if( state.wave == 1 )
      {
        setPair( 0, { center.x, center.y, center.z - StartRadius }, { center.x, center.y, center.z + StartRadius } );
        setPair( 1, { center.x + StartRadius, center.y, center.z }, { center.x - StartRadius, center.y, center.z } );
      }
      else if( state.wave == 2 )
      {
        setPair( 0, { center.x, center.y, center.z - 8.f }, { center.x, center.y, center.z + 8.f } );
        setPair( 1, { center.x + StartRadius, center.y, center.z + 4.f }, { center.x - StartRadius, center.y, center.z + 4.f } );
        setPair( 2, { center.x + StartRadius, center.y, center.z - 4.f }, { center.x - StartRadius, center.y, center.z - 4.f } );
      }
      else
      {
        const Common::Vector3 corners[ 4 ] = {
          { center.x, center.y, center.z - 12.f }, { center.x + 12.f, center.y, center.z },
          { center.x, center.y, center.z + 12.f }, { center.x - 12.f, center.y, center.z }
        };
        for( unsigned pair = 0; pair < 4; ++pair )
        {
          const auto& a = corners[ pair ];
          const auto& b = corners[ ( pair + 1 ) % 4 ];
          const auto edge = b - a;
          const float len = std::sqrt( edge.x * edge.x + edge.z * edge.z );
          const float t = len > 1e-6f ? 2.f / len : 0.f;
          setPair( pair, a + edge * t, b - edge * t );
        }
      }
      for( unsigned i = 0; i < count; ++i )
      {
        auto orb = m_instance.createBNpcFromLayoutIdNoPush( OrbLayout, 3000, Common::Enemy );
        if( !orb )
        {
          state.orbs = {};
          return false;
        }
        orb->setEncounterHp( 3000 );
        orb->resetFlags( Entity::Untargetable | Entity::PassiveObject | Entity::Immobile |
                         Entity::NoRoam | Entity::AutoAttackDisabled );
        orb->setPos( state.pos[ i ], false );
        state.orbs[ i ] = orb;
      }
      for( unsigned i = 0; i < count; ++i )
        if( state.orbs[ i ] )
        {
          m_instance.pushActor( state.orbs[ i ] );
          state.orbs[ i ]->sendPositionUpdate( now );
        }
      return true;
    };
    if( state.phase != Ultima::Phase::Orbs )
    {
      if( now < state.nextAt )
        return;
      if( state.phase == Ultima::Phase::Approach )
      {
        ultimaAirships( state.wave, 15, boss );
        state.phase = Ultima::Phase::Falling;
        state.nextAt = now + 15000;
        return;
      }
      if( state.phase == Ultima::Phase::Falling )
      {
        ultimaAirships( state.wave, 26, boss );
        state.phase = Ultima::Phase::Impact;
        state.nextAt = now + 2000;
        return;
      }
      if( state.phase == Ultima::Phase::Impact )
      {
        ultimaAirships( state.wave, 16, boss );
        state.phase = Ultima::Phase::Recovery;
        state.nextAt = now + 4000;
        return;
      }
      ultimaAirships( state.wave, 17, nullptr );
      state.phase = Ultima::Phase::Orbs;
      ++state.wave;
      state.pairCount = state.wave + 1;
      state.started = false;
    }
    if( !state.started )
    {
      if( state.wave == 1 && boss->getHpPercent() > 30 )
        return;
      if( !spawnWave( fight->getArenaCenter() ) )
        return;
      state.started = true;
      state.moveAt = now + NoticeMs;
      if( state.wave > 1 )
      {
        Action::ActionResultBuilder boom( boss, 1511, 0.f, m_instance.getNextActionResultId(), 0 );
        boom.setMainTarget( boss->getId() );
        boom.sendActionResults( { boss } );
      }
      for( const auto& [ id, player ] : m_instance.getPlayers() )
        if( player && player->isAlive() && player->getTerritoryId() == m_instance.getGuId() &&
            fight->isPositionInside( player->getPos() ) )
          Manager::PlayerMgr::sendServerNotice( *player,
            "Aetheric Boom: step into an orb to consume the linked pair!" );
      return;
    }
    std::array< Common::Vector3, 8 > next = state.pos;
    std::array< float, 4 > pairProgress{};
    const uint64_t elapsed = now > state.moveAt ? now - state.moveAt : 0;
    for( unsigned pair = 0; pair < state.pairCount; ++pair )
    {
      if( state.consumed[ pair ] )
        continue;
      const unsigned first = pair * 2, second = first + 1;
      const uint64_t ms = pairMs( state.wave, pair );
      const float progress = ms > 0 ? std::min( 1.f, static_cast< float >( elapsed ) / static_cast< float >( ms ) ) : 1.f;
      pairProgress[ pair ] = progress;
      const auto mid = ( state.from[ first ] + state.from[ second ] ) * 0.5f;
      if( state.orbs[ first ] )
        next[ first ] = state.from[ first ] + ( mid - state.from[ first ] ) * progress;
      if( state.orbs[ second ] )
        next[ second ] = state.from[ second ] + ( mid - state.from[ second ] ) * progress;
    }

    auto inRadius = []( const Common::Vector3& a, const Common::Vector3& b, float radius ) {
      if( std::abs( a.y - b.y ) > 4.f )
        return false;
      const float dx = a.x - b.x, dz = a.z - b.z;
      return dx * dx + dz * dz <= radius * radius;
    };
    auto closest = []( const Common::Vector3& a, const Common::Vector3& b, const Common::Vector3& p ) {
      const float dx = b.x - a.x, dz = b.z - a.z;
      const float len = dx * dx + dz * dz;
      const float t = len > 1e-6f ? std::clamp( ( ( p.x - a.x ) * dx + ( p.z - a.z ) * dz ) / len, 0.f, 1.f ) : 0.f;
      return Common::Vector3{ a.x + dx * t, a.y + ( b.y - a.y ) * t, a.z + dz * t };
    };
    auto living = [ & ] {
      std::vector< Entity::PlayerPtr > party;
      for( const auto& actor : dungeonParty( m_instance ) )
        if( auto player = actor->getAsPlayer(); player && player->isAlive() && player->getTerritoryId() == m_instance.getGuId() &&
            fight->isPositionInside( player->getPos() ) )
          party.push_back( player );
      return party;
    };
    auto removeOrb = [ & ]( unsigned i ) {
      if( state.orbs[ i ] )
      {
        m_instance.removeActor( state.orbs[ i ] );
        state.orbs[ i ].reset();
      }
    };

    for( unsigned pair = 0; pair < state.pairCount; ++pair )
    {
      if( state.consumed[ pair ] )
        continue;
      const unsigned first = pair * 2, second = first + 1;
      Entity::PlayerPtr hitPlayer;
      Common::Vector3 blast{};
      float best = 0.f;
      for( unsigned i : { first, second } )
      {
        if( !state.orbs[ i ] )
          continue;
        for( const auto& player : living() )
        {
          const auto point = closest( state.pos[ i ], next[ i ], player->getPos() );
          if( !inRadius( point, player->getPos(), ContactRadius ) )
            continue;
          const float dx = point.x - player->getPos().x, dz = point.z - player->getPos().z;
          const float dist = dx * dx + dz * dz;
          if( !hitPlayer || dist < best || ( dist == best && player->getId() < hitPlayer->getId() ) )
          {
            hitPlayer = player;
            blast = point;
            best = dist;
          }
        }
      }
      if( hitPlayer )
      {
        removeOrb( first );
        removeOrb( second );
        state.consumed[ pair ] = true;
        std::vector< Entity::PlayerPtr > targets;
        for( const auto& player : living() )
          if( inRadius( blast, player->getPos(), ShareRadius ) )
            targets.push_back( player );
        if( !targets.empty() )
        {
          const uint32_t share = std::max< uint32_t >( 1, ( ShareDamage + static_cast< uint32_t >( targets.size() ) - 1 ) /
                                                          static_cast< uint32_t >( targets.size() ) );
          for( const auto& target : targets )
            target->takeDamage( share, true, boss->getId(), true );
        }
        continue;
      }
      if( pairProgress[ pair ] >= 1.f )
      {
        for( const auto& player : living() )
          player->takeDamage( player->getHp(), true, boss->getId(), true );
        cleanup();
        state.done = true;
        return;
      }
    }
    bool cleared = true;
    for( unsigned pair = 0; pair < state.pairCount; ++pair )
      if( !state.consumed[ pair ] )
      {
        cleared = false;
        break;
      }
    if( cleared )
    {
      if( state.wave >= 3 )
      {
        cleanup();
        state.done = true;
        return;
      }
      cleanup();
      state.phase = Ultima::Phase::Approach;
      state.nextAt = now + 4000;
      state.moveAt = 0;
      return;
    }
    if( now > state.moveAt )
      for( unsigned pair = 0; pair < state.pairCount; ++pair )
      {
        if( state.consumed[ pair ] )
          continue;
        for( unsigned i = pair * 2; i < pair * 2 + 2; ++i )
          if( state.orbs[ i ] )
          {
            state.pos[ i ] = next[ i ];
            state.orbs[ i ]->setPos( state.pos[ i ] );
            state.orbs[ i ]->sendPositionUpdate( now );
          }
      }
  }

  void Dungeon::updateGaruda( uint64_t now )
  {
    using Phase = HowlingEye::Phase;
    using Jump = HowlingEye::Jump;
    auto& eye = m_garuda;
    auto fight = m_instance.getEncounter( "Garuda" );
    auto boss = fight ? fight->getBNpc( 4246177 ) : nullptr;
    if( !boss || !boss->isAlive() || fight->getStatus() != Encounter::EncounterStatus::ACTIVE )
    {
      eye = {};
      return;
    }

    auto talk = [&]( uint32_t row ) {
      for( const auto& [ id, player ] : m_instance.getPlayers() )
        Manager::PlayerMgr::sendBattleTalk( *player, row, m_instance.getDirectorId(), 2, 1644, boss->getId(), 4000 );
    };
    auto announce = [&]( uint32_t row ) {
      if( !m_instance.getPlayers().empty() )
        m_instance.sendEventLogMessage( *m_instance.getPlayers().begin()->second, m_instance, row );
    };
    if( eye.bossId != boss->getId() )
    {
      eye = {};
      eye.bossId = boss->getId();
      talk( 3700 );
    }

    const auto center = fight->getPos();
    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    // The invisible layout stays at the arena origin while Garuda changes
    // targets. Recast the native ring there, independently of her rotation.
    if( eye.stormAt && now >= eye.stormAt )
    {
      auto wind = fight->getBNpc( 4246419 );
      if( !wind )
      {
        wind = fight->spawnParticipant( 4246419, 0, 0, 0, &center );
        if( wind )
          announce( 2119 );
      }
      if( wind && !wind->getCurrentAction() &&
          actions.handleTargetedAction( *wind, 664, wind->getId(), 0, 180 ) )
        eye.stormAt = now + 5200;
    }

    // Stop on the near face. Separate feathers sharing a pillar instead of
    // making them cross it to reach a single point on the far side.
    auto aimPlume = [&]( HowlingEye::Plume& flight, const Common::Vector3& from, unsigned first, float side ) {
      flight.rock = 0;
      for( unsigned i = 0; i < 4; ++i )
      {
        auto rock = fight->getBNpc( 4246138 + ( first + i ) % 4 );
        if( !rock || !rock->isAlive() )
          continue;
        flight.rock = rock->getLayoutId();
        auto pos = rock->getPos();
        pos.y = center.y;
        const auto d = from - pos;
        const float len = std::max( 0.1f, std::hypot( d.x, d.z ) );
        flight.destination = { pos.x + ( 2.f * d.x - side * d.z ) / len, pos.y,
                               pos.z + ( 2.f * d.z + side * d.x ) / len };
        break;
      }
    };
    for( auto it = eye.plumes.begin(); it != eye.plumes.end(); )
    {
      auto plume = m_instance.getActiveBNpcByEntityId( it->actorId );
      if( !plume || !plume->isAlive() )
      {
        it = eye.plumes.erase( it );
        continue;
      }
      if( it->rock )
      {
        auto rock = fight->getBNpc( it->rock );
        if( !rock || !rock->isAlive() )
          aimPlume( *it, plume->getPos(), it->actorId % 4, 0.f );
      }
      if( !it->rock )
      {
        if( auto target = plume->hateListGetHighest() )
          it->destination = target->getPos();
      }
      // Scripted flight bypasses the normal combat movement controller.
      // Advance the clock even while bound to prevent a catch-up leap.
      if( now > it->depart && !plume->hasStatusEffectByFlag( Common::StatusEffectFlag::LockMovement ) &&
          !plume->hasStatusEffectByFlag( Common::StatusEffectFlag::LockControl ) &&
          ( plume->getPos() - it->destination ).lengthSq() > 0.01f )
      {
        auto moved = std::max( eye.moveAt, it->depart );
        moveScriptedActor( *plume, it->destination, 2.8f, moved, now );
      }
      if( now < it->expires )
      {
        ++it;
        continue;
      }
      // Featherlance is instant. A stunned plume must stay tracked until it
      // can burst or the party kills it.
      if( !actions.handleTargetedAction( *plume, 665, plume->getId(), 0, 135 ) )
      {
        ++it;
        continue;
      }
      if( plume->isAlive() )
        plume->takeDamage( plume->getHp(), false );
      it = eye.plumes.erase( it );
    }
    eye.moveAt = now;

    // Early feathers fan out from Garuda. Later waves converge from the rim.
    // Repeated layouts use independent encounter slots, including on reset.
    auto feathers = [&]( unsigned count, bool outer ) {
      Encounter::TimepointDataBNpcSpawner wave;
      wave.m_layoutId = outer ? 4246291 : 4246290;
      wave.m_count = wave.m_maxCount = count;
      for( unsigned i = 0; i < count; ++i )
      {
        const auto angle = 6.2831853f * ( i + ( outer ? 0.5f : 0.f ) ) / count;
        auto pos = outer ? center : boss->getPos();
        const float radius = outer ? 19.f : 1.f;
        wave.m_positions.push_back( { pos.x + radius * std::sin( angle ), pos.y, pos.z + radius * std::cos( angle ) } );
      }
      std::vector< Entity::BNpcPtr > created;
      fight->spawnWave( boss, wave, &created );
      if( created.empty() )
        return;
      announce( 2120 );
      unsigned index = 0;
      for( auto& plume : created )
      {
        const auto from = plume->getPos();
        const unsigned quadrant = ( from.x > center.x ? 1u : 0u ) + ( from.z < center.z ? 2u : 0u );
        const auto depart = now + ( outer ? 0 : 2400 + 180 * index );
        eye.plumes.push_back( { plume->getId(), 0, depart, now + ( outer ? 26000 : 17500 ) + 400 * index, center } );
        aimPlume( eye.plumes.back(), from, outer ? quadrant : index, outer ? 0.f : index < 4 ? -0.9f : 0.9f );
        ++index;
      }
    };

    if( eye.waveAt && now >= eye.waveAt )
    {
      const bool late = eye.jump == Jump::Shriek;
      feathers( eye.jump == Jump::South ? 6 : 8, late );
      eye.waveAt = 0;
    }
    if( now < eye.due || boss->getCurrentAction() || boss->isFacingLocked() )
      return;

    const auto play = [&]( uint32_t timeline ) {
      Network::Util::Packet::sendActorControl( boss->getInRangePlayerIds(), boss->getId(),
                                               Network::ActorControl::PlayCharacterActionTimeline, timeline );
    };
    switch( eye.phase )
    {
      case Phase::Ground:
      {
        const auto hp = boss->getHpPercent();
        if( eye.waveAt || !eye.plumes.empty() ||
            ( eye.jump == Jump::North && hp > 80 ) || ( eye.jump == Jump::South && hp > 60 ) ||
            ( eye.jump == Jump::Plumes && hp > 50 ) || ( eye.jump == Jump::Blast && hp > 43 ) )
          return;
        eye.addedFlags = ( Entity::Immobile | Entity::TurningDisabled | Entity::AutoAttackDisabled |
                           Entity::Untargetable ) & ~boss->getFlags();
        boss->setFlag( eye.addedFlags );
        boss->setInvincibilityType( Common::InvincibilityIgnoreDamage );
        play( 1415 ); // m0095 warp in, last frame 43
        eye.phase = Phase::Depart;
        eye.due = now + 1500;
        return;
      }
      case Phase::Depart:
      {
        auto pos = center;
        if( eye.jump == Jump::North || eye.jump == Jump::Shriek )
          pos = boss->getSpawnPos();
        if( eye.jump == Jump::South )
          pos.z += 18.f;
        auto aim = center;
        if( eye.jump == Jump::Song )
          if( auto target = boss->hateListGetHighest() )
            aim = target->getPos();
        boss->setRot( std::atan2( aim.x - pos.x, aim.z - pos.z ) );
        boss->warpTo( pos );
        play( 1416 ); // m0095 warp out, 32 frames
        if( eye.jump == Jump::Blast )
          talk( 3702 );
        else if( eye.jump == Jump::Plumes )
          talk( 3701 );
        eye.phase = Phase::Return;
        eye.due = now + 1100;
        return;
      }
      case Phase::Return:
      {
        boss->removeFlag( eye.addedFlags & Entity::Untargetable );
        boss->setInvincibilityType( Common::InvincibilityNone );
        if( eye.jump == Jump::Plumes )
        {
          feathers( 8, true );
          eye.phase = Phase::Recover;
          eye.due = now + 1000;
          return;
        }
        const bool blast = eye.jump == Jump::Blast;
        const auto action = blast ? 662 : eye.jump == Jump::Song ? 660 :
                              eye.jump == Jump::Shriek ? 661 : 667;
        if( !actions.handleTargetedAction( *boss, action, boss->getId(), 0, blast ? 360 : 560 ) )
          return;
        eye.cast = boss->getCurrentAction();
        eye.phase = Phase::Casting;
        return;
      }
      case Phase::Casting:
        if( !eye.cast || eye.cast->isInterrupted() )
        {
          eye.phase = Phase::Return;
          eye.due = now + 1000;
          return;
        }
        eye.cast.reset();
        eye.phase = Phase::Recover;
        eye.due = now + ( eye.jump == Jump::Blast ? 4400 : 2200 );
        return;
      case Phase::Recover:
        boss->removeFlag( eye.addedFlags );
        eye.phase = Phase::Ground;
        eye.due = now + 3000;
        switch( eye.jump )
        {
          case Jump::North:
          case Jump::South:
            eye.jump = eye.jump == Jump::North ? Jump::South : Jump::Plumes;
            eye.waveAt = now + 10000;
            break;
          case Jump::Plumes:
            eye.jump = Jump::Blast;
            break;
          case Jump::Blast:
            talk( 3703 );
            eye.stormAt = now + 11600;
            eye.due = now + 32500;
            eye.jump = Jump::Song;
            break;
          case Jump::Song:
            eye.waveAt = now + 10000;
            eye.due = now + 38000;
            eye.jump = Jump::Shriek;
            break;
          case Jump::Shriek:
            eye.due = now + 24000;
            eye.jump = Jump::Song;
            break;
        }
        return;
    }
  }

  void Dungeon::updateObjectives( const std::string& key, uint64_t now )
  {
    const auto content = m_instance.getInstanceContentId();
    if( content == 20003 && key == "Garuda" )
    {
      auto fight = m_instance.getEncounter( key );
      for( int i = 0; i < 4; ++i )
      {
        auto rock = m_instance.getEObjByName( i ? "sgbg_r1fa_a_rockcol_" + std::to_string( i ) : "sgbg_r1fa_a_rockcol" );
        auto monolith = fight->getBNpc( 4246138 + i );
        const bool gone = !monolith || !monolith->isAlive();
        if( ( rock->getPermissionInvisibility() != 0 ) != gone )
          rock->setHidden( gone );
      }
    }
    if( content == 3 && key == "Gyges" )
      updateGyges( now );
    if( content == 6 && key == "Sentry" )
    {
      auto fight = m_instance.getEncounter( key );
      auto sentry = fight->getBNpc( 3633689 );
      if( sentry && sentry->isAlive() && sentry->getHpPercent() <= 50 && fight->getStatus() == Encounter::EncounterStatus::ACTIVE )
      {
        fight->setStatus( Encounter::EncounterStatus::SUCCESS );
        fight->removeBNpcs( true );
      }
    }
    if( content == 9 )
      updateQarn( key, now );
    if( content == 10013 )
      updateCamio( now );
    if( content == 10014 )
      updateGiants();
    if( content == 10005 )
      updateBattrap( now );
    if( content == 10006 )
      updateRedbellies( now );
    if( content == 10008 )
      updateGoblinBombs( key, now );
    if( content == 10009 )
      updateBubbles( now );
    if( content == 10010 )
      updateBlueFlames();
    if( content == 10004 && key == "GilTurtle" )
    {
      auto fight = m_instance.getEncounter( key );
      auto turtle = fight->getBNpc( 3538835 );
      auto sprite = fight->getBNpc( 4098240 );
      if( turtle && turtle->getHpPercent() <= 25 && sprite && !sprite->isAlive() )
        m_partyDestination = m_instance.getEObjByName( "Herbpatch" )->getPos();
      else
        m_partyDestination.reset();
    }
  }

  namespace
  {
    constexpr std::array< const char*, 4 > YggrStatues{
      "sgpl_f1d7_a1_gar0", "sgpl_f1d7_a1_gar0_1", "sgpl_f1d7_a1_gar0_2", "sgpl_f1d7_a1_gar0_3"
    };

    bool yggrCovers( const Common::Vector3& from, const Common::Vector3& to, const Common::Vector3& statue )
    {
      const float dx = to.x - from.x;
      const float dz = to.z - from.z;
      const float lengthSq = dx * dx + dz * dz;
      if( lengthSq <= 0.f )
        return false;
      const float px = statue.x - from.x;
      const float pz = statue.z - from.z;
      const float t = ( px * dx + pz * dz ) / lengthSq;
      if( t <= 0.f || t >= 1.f )
        return false;
      const float ox = from.x + dx * t - statue.x;
      const float oz = from.z + dz * t - statue.z;
      return ox * ox + oz * oz <= 4.f;
    }
  }

  void Dungeon::resetYggr()
  {
    auto& state = m_yggr;
    state.active = false;
    state.prepared = false;
    state.hits = 0;
    state.nextPulse = 0;
    state.caster.reset();
    state.target.reset();
    state.durability.fill( 4 );
    for( size_t i = 0; i < YggrStatues.size(); ++i )
      if( auto statue = m_instance.getEObjByName( YggrStatues[ i ] ) )
        statue->setHidden( false );
  }

  void Dungeon::startYggr( Entity::CharaPtr source, Entity::CharaPtr target )
  {
    if( m_instance.getInstanceContentId() != 29 || !source || !target || !source->isAlive() ||
        !target->isAlive() || !target->isPlayer() ||
        source->getTerritoryId() != m_instance.getGuId() ||
        target->getTerritoryId() != m_instance.getGuId() )
      return;
    auto& state = m_yggr;
    state.caster = source;
    state.target = target;
    state.nextPulse = m_tickCount + 3000;
    Manager::PlayerMgr::sendServerNotice( *target->getAsPlayer(), "Anchag targets you with Yggr. Take cover behind a statue!" );
    state.hits = 0;
    state.active = true;
    state.prepared = true;
  }

  void Dungeon::updateYggr( uint64_t now )
  {
    auto fight = m_instance.getEncounter( "Anchag" );
    const bool encounterActive = fight && fight->getStatus() == Encounter::EncounterStatus::ACTIVE;
    auto& state = m_yggr;
    if( !encounterActive )
    {
      if( state.prepared || state.active )
        resetYggr();
      return;
    }
    state.prepared = true;
    if( !state.active )
      return;

    auto caster = state.caster.lock();
    auto target = state.target.lock();
    bool wipe = true;
    for( const auto& [ id, player ] : m_instance.getPlayers() )
      if( player && player->isAlive() && player->getTerritoryId() == m_instance.getGuId() )
      {
        wipe = false;
        break;
      }
    const auto guId = m_instance.getGuId();
    if( !caster || !target || !caster->isAlive() || !target->isAlive() || !target->isPlayer() ||
        caster->getTerritoryId() != guId || target->getTerritoryId() != guId || wipe )
    {
      state.active = false;
      state.hits = 0;
      state.nextPulse = 0;
      state.caster.reset();
      state.target.reset();
      if( wipe )
        resetYggr();
      return;
    }

    if( now < state.nextPulse )
      return;
    state.nextPulse = now + 1000;
    ++state.hits;
    int covering = -1;
    for( size_t i = 0; i < state.durability.size(); ++i )
    {
      if( !state.durability[ i ] )
        continue;
      auto statue = m_instance.getEObjByName( YggrStatues[ i ] );
      if( !statue || statue->getPermissionInvisibility() )
        continue;
      if( yggrCovers( caster->getPos(), target->getPos(), statue->getPos() ) )
      {
        covering = static_cast< int >( i );
        break;
      }
    }
    if( covering >= 0 )
    {
      if( --state.durability[ covering ] == 0 )
        if( auto statue = m_instance.getEObjByName( YggrStatues[ covering ] ) )
          statue->setHidden( true );
    }
    else
    {
      target->takeDamage( 150u * state.hits, true, caster->getId(), true );
    }
    if( state.hits >= 4 )
    {
      state.active = false;
      state.hits = 0;
      state.nextPulse = 0;
      state.caster.reset();
      state.target.reset();
    }
  }
}
