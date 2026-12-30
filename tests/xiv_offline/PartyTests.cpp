#include "TestSuites.h"
#include "SimulationClock.h"
#include "AI/Fsm/StateCombat.h"
#include <Network/PacketWrappers/RecastGroupPacket.h>
#include "OfflineParty.h"
#include "OfflinePartyInternal.h"
#include "OfflineRules.h"
#include "Actor/CombatDamage.h"
#include "Encounter/Encounter.h"
#include "Territory/InstanceContent.h"
#include "Territory/Dungeon.h"
#include "Territory/DutyIntro.h"
#include "Script/ScriptMgr.h"
#include "Navi/NaviProvider.h"
#include "Action/ActionResult.h"
#include "Task/ActionIntegrityTask.h"
#include <Manager/DebugCommandMgr.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <thread>

#include <Exd/ExdData.h>
#include <Logging/Logger.h>
#include <Network/CommonActorControl.h>
#include <Network/GameConnection.h>
#include <Network/Hive.h>
#include <Network/PacketContainer.h>
#include <Network/GamePacketParser.h>
#include <Network/PacketDef/Zone/ServerZoneDef.h>
#include "OfflineRoster.h"
#include "OfflineGear.h"
#include <Service.h>
#include <Random/RNGMgr.h>
#include <Util/Util.h>
#include <Util/UtilMath.h>

#include "Action/Action.h"
#include "Action/ActionResultBuilder.h"
#include "AI/EnemySkills.h"
#include "Action/Resurrection.h"
#include "Actor/BNpc.h"
#include "Actor/Player.h"
#include "CompanionCombat.h"
#include "CompanionTactics.h"
#include "CompanionGear.h"
#include <Manager/LootTableMgr.h>
#include <StatusEffect/StatusEffect.h>
#include "CompanionNavigation.h"
#include "CompanionWarp.h"
#include "LivingWorld.h"
#include "AdventurerLife.h"
#include "AdventurerTasks.h"
#include "Event/EventDefs.h"
#include "Inventory/Item.h"
#include "Inventory/ItemContainer.h"
#include "Manager/ActionMgr.h"
#include "Notifications/PlayerEvents.h"
#include "Actor/EventObject.h"
#include "Network/PacketWrappers/NpcSpawnPacket.h"
#include "Network/PacketWrappers/ActorCastPacket.h"
#include "Network/PacketWrappers/HateListPacket.h"
#include "Manager/ChatChannelMgr.h"
#include "Manager/EventMgr.h"
#include "Manager/PartyMgr.h"
#include "Manager/PlayerMgr.h"
#include "Manager/QuestMgr.h"
#include "Manager/TaskMgr.h"
#include "Manager/TerritoryMgr.h"
#include "Manager/FateMgr.h"
#include "Math/CalcStats.h"
#include "Network/PacketWrappers/HudParamPacket.h"
#include "Network/PacketWrappers/InitZonePacket.h"
#include "Network/PacketWrappers/ModelEquipPacket.h"
#include "Network/PacketWrappers/MountPackets.h"
#include "Network/PacketWrappers/MoveActorPacket.h"
#include "Network/PacketWrappers/PlayerSpawnPacket.h"
#include "Network/PacketWrappers/InspectPacket.h"
#include "CompanyChecks.h"
#include "CompanyRosterTests.h"
#include "CompanyLifecycleTests.h"
#include <cstdlib>
#include "Network/Util/PacketUtil.h"
#include "Territory/Territory.h"
#include "WorldServer.h"

using namespace Sapphire;
using namespace Sapphire::World;
using namespace Sapphire::Network::Packets::WorldPackets::Server;

using namespace Sapphire::World::OfflinePartyDetail;
using namespace Sapphire::World::Tests;
namespace fs = std::filesystem;

static bool testMountPackets( uint32_t rider )
{
  using namespace Sapphire::Network::Packets;

  // Check the final segment, including any padding added by the send buffer.
  auto matches = [rider]( FFXIVPacketBasePtr packet, uint16_t opcode, std::initializer_list< uint32_t > body )
  {
    PacketContainer container;
    container.addPacket( packet );
    std::vector< uint8_t > bytes;
    container.fillSendBuffer( bytes );

    FFXIVARR_PACKET_SEGMENT_HEADER segment;
    FFXIVARR_IPC_HEADER ipc;
    const auto bodySize = body.size() * sizeof( uint32_t );
    const auto segmentSize = sizeof( segment ) + sizeof( ipc ) + bodySize;
    if( bytes.size() != sizeof( FFXIVARR_PACKET_HEADER ) + segmentSize )
    {
      return false;
    }

    const auto* data = bytes.data() + sizeof( FFXIVARR_PACKET_HEADER );
    std::memcpy( &segment, data, sizeof( segment ) );
    std::memcpy( &ipc, data + sizeof( segment ), sizeof( ipc ) );
    return segment.size == segmentSize && segment.source_actor == rider && segment.target_actor == rider &&
           ipc.type == opcode && std::memcmp( data + sizeof( segment ) + sizeof( ipc ), body.begin(), bodySize ) == 0;
  };

  auto mount = makeZonePacket< FFXIVIpcMount >( rider );
  if( !matches( mount, 0x200, { 0, 0, 0, 0 } ) )
  {
    return false;
  }
  mount->data().id = 1;
  mount->data().stain = 36;
  mount->data().head = 0x10002;
  mount->data().body = 0x20005;
  mount->data().feet = 0x30006;
  return matches( mount, 0x200, { 0x2401, 0x10002, 0x20005, 0x30006 } ) &&
         matches( makeDismountResult( rider, 1 ), 0x143, { 915, 1, 0, 0, 0, 0, 0, 0 } ) &&
         matches( makeDismountResult( rider, 0x12fe ), 0x143, { 915, 254, 0, 0, 0, 0, 0, 0 } ) &&
         matches( makeDismountResult( rider, 255 ), 0x143, { 915, 255, 0, 0, 0, 0, 0, 0 } );
}

static bool testCompanionMovement()
{
  struct TestMember : Entity::Player {
    bool warped = false;

    void setPos( float x, float y, float z, bool broadcastUpdate, bool sendPacketToSelf ) override
    {
      warped = true;
    }
  };

  auto pMember = std::make_shared< TestMember >();
  pMember->setId( FIRST_COMPANION_ID );
  pMember->Chara::setPos( { 0.f, 0.f, 0.f }, false );
  pMember->setRot( 0.f );
  auto pWalk = moveCompanion( *pMember, { 0.f, 0.f, 0.24f }, 2.4f );
  auto pRun = moveCompanion( *pMember, { 0.f, 0.f, 0.91f }, 6.7f );
  if( pMember->warped || pMember->getPos().z != 0.91f || pWalk->data().animationType != Common::MoveType::Walking ||
      pWalk->data().animationSpeed != 24 || pRun->data().animationType != Common::MoveType::Running ||
      pRun->data().animationSpeed != 67 ||
      pRun->getSourceActor() != pMember->getId() || pRun->getTargetActor() != pMember->getId() ||
      pRun->data().pos[ 2 ] != Common::Util::floatToUInt16( 0.91f ) )
    return false;

  pMember->setRot( 3.1f );
  moveCompanion( *pMember, { -0.05f, 0.f, 0.f }, 9.f );
  if( pMember->warped || pMember->getRot() < -PI || pMember->getRot() > -3.f )
    return false;

  Logger::info( "Companion walking and running without position warps passed" );
  auto packets = teleportRegroup( *pMember, { 10.f, 3.f, -5.f } );
  if( packets.size() != 2 || pMember->warped || pMember->getPos().x != 10.f )
    return false;
  auto warp = std::dynamic_pointer_cast< WarpPacket >( packets.front() );
  auto appear = std::dynamic_pointer_cast< ActorControlPacket >( packets.back() );
  if( !warp || warp->getSourceActor() != FIRST_COMPANION_ID || warp->data().Type != Common::WARP_TYPE_TELEPO ||
      warp->data().x != 10.f || warp->data().y != 3.f || warp->data().z != -5.f ||
      !appear || appear->getSourceActor() != FIRST_COMPANION_ID || appear->data().category != Network::ActorControl::Appear ||
      appear->data().param1 != 3 )
    return false;
  auto depart = companionDeparture( FIRST_COMPANION_ID, 131 );
  static_assert( sizeof( FFXIVIpcActorControl ) == 24 );
  if( depart->getSourceActor() != FIRST_COMPANION_ID || depart->data().category != Network::ActorControl::ActorDespawnEffect ||
      depart->data().param1 != 4 || depart->data().param2 != 131 || depart->data().param3 ||
      depart->data().param4 || depart->data().param5 != 1 )
    return false;
  Logger::info( "Companion observer warp, arrival and departure packets passed" );
  return true;
}

namespace Sapphire::World
{
  class OfflinePartyTest : private OfflineParty
  {
  public:
    using OfflineParty::refreshStats;
    static bool testAdventurerGear();
    static bool testLightParty( uint32_t content, bool testFall = false, bool testBreaks = false );
    static bool testDungeonParty( InstanceContent& area, const Entity::PlayerPtr& owner, const Entity::PlayerPtr& tank,
                             SimulationClock::Scope& clock );
    static bool run( const Common::Vector3& start );
  };
}// namespace Sapphire::World

void Tests::equipAdventurer( Entity::Player& player, const Equipment& items )
{
  CompanionGear gear;
  OfflinePartyTest::refreshStats( player, gear, true );
  if( !items[ Common::MainHand ] )
    return;

  auto& equipped = gear.getEquipped()->getItemMap();
  equipped.clear();
  for( uint16_t slot = 0; slot < items.size(); ++slot )
  {
    if( items[ slot ] )
      equipped[ slot ] = make_Item( slot + 1, items[ slot ] );
  }
  player.calculateStats();
  player.calculateItemLevel();
  player.resetHp();
  player.resetMp();
}

static bool loginAndCall( Entity::Player& owner, uint64_t tick )
{
  OfflineParty::update( owner, tick - 100 );
  if( owner.getPartyId() || OfflineParty::find( FIRST_COMPANION_ID ) ||
      !OfflineParty::handleCommand( owner, "!vparty call" ) )
    return false;
  OfflineParty::update( owner, tick );
  return owner.getPartyId() != 0;
}

// Exercise each arena at entry level. Only travel between rooms is skipped.
// The owner attacks the boss throughout. Companions handle adds.
bool OfflinePartyTest::testDungeonParty( InstanceContent& area, const Entity::PlayerPtr& owner, const Entity::PlayerPtr& tank,
                                   SimulationClock::Scope& clock )
{
  auto& tasks = Common::Service< Manager::TaskMgr >::ref();
  auto& players = Common::Service< Manager::PlayerMgr >::ref();
  auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
  auto& actions = Common::Service< Manager::ActionMgr >::ref();
  auto& events = Common::Service< Manager::EventMgr >::ref();
  auto& dungeon = area.getDungeon();
  auto use = [&]( const std::string& name, bool repeatable = false ) {
    auto object = area.getEObjByName( name );
    if( !object || object->getPermissionInvisibility() )
      return false;
    owner->setPos( object->getPos(), false );
    auto id = area.getDirectorId();
    if( area.getInstanceContentId() == 11 || area.getInstanceContentId() == 15 )
      if( const auto row = Common::Service< Data::ExdData >::ref().getRow< Excel::EObj >( object->getBaseId() ) )
        id = row->data().EventHandler;
    events.eventStart( *owner, object->getId(), id, Event::EventHandler::Talk, 0, 0 );
    area.onTalk( *owner, id, object->getId() );
    events.checkEvent( *owner, id );
    if( auto action = owner->getCurrentAction() )
    {
      action->execute();
      owner->setCurrentAction( nullptr );
    }
    if( area.getInstanceContentId() == 15 )
    {
      // Advance the duty while operating a cannon or moving between objectives.
      const int ticks = name.find( "MarkXLIIIantiaircraftcannon" ) == 0 ? 20 : 10;
      for( int i = 0; i < ticks; ++i )
      {
        clock.advance( 100 );
        const auto now = Common::Util::getTimeMs();
        tasks.update( now );
        owner->Chara::update( now );
        players.onUpdate( *owner, now );
        dungeon.update( now );
        // The last searchlight and the final cannon hit start director
        // movies independently of proximity to a boss arena.
        if( owner->isInCutscene() && ( name.find( "Searchlightterminal_" ) == 0 ||
                                      name.find( "MarkXLIIIantiaircraftcannon" ) == 0 ) )
        {
          events.handleReturnEventScene( *owner, area.getDirectorId(), 3, 0, 1, { 0 } );
          events.checkEvent( *owner, area.getDirectorId() );
        }
      }
    }
    if( area.getInstanceContentId() == 15 && name.find( "Unstablepaneling" ) == 0 )
      return !dungeon.isCurrentObjective( name ) && ( object->getState() == 6 || object->getState() == 5 );
    return ( object->getPermissionInvisibility() == 0 ) == repeatable;
  };
  auto shift = [&]( const std::string& name, const Common::Vector3& checkpoint ) {
    if( !dungeon.isCurrentObjective( name ) || !use( name, true ) )
      return false;
    // Let WarpMgr finish the passage before moving the party to the next pull.
    for( int i = 0; i < 25; ++i )
    {
      clock.advance( 100 );
      auto now = Common::Util::getTimeMs();
      tasks.update( now );
      owner->Chara::update( now );
      players.onUpdate( *owner, now );
      if( area.getInstanceContentId() == 13 )
        dungeon.update( now );
    }
    const auto current = dungeon.getCheckpoint();
    return !dungeon.isCurrentObjective( name ) &&
           current && Common::Util::distance( *current, checkpoint ) <= 0.1f;
  };
  auto terminal = [&]( const std::string& name ) {
    auto object = area.getEObjByName( name );
    if( !object || !dungeon.isCurrentObjective( name ) )
      return false;
    owner->setPos( object->getPos(), false );
    for( int i = 0; i < 101; ++i )
    {
      if( i > 0 )
        clock.advance( 100 );
      auto now = Common::Util::getTimeMs();
      tasks.update( now );
      scripts.onInstanceUpdate( area, now );
      dungeon.update( now );
      if( i < 100 && !dungeon.isCurrentObjective( name ) )
        return false;
    }
    return !dungeon.isCurrentObjective( name );
  };
  // Trash packs are cleared directly; the actual party fights the three bosses.
  auto clearPack = [&]( const char* name, const std::vector< uint32_t >& layouts ) {
    auto pack = area.getEncounter( name );
    if( !pack )
      return false;
    for( auto layout : layouts )
    {
      auto mob = pack->getBNpc( layout );
      if( !mob || !mob->isAlive() )
        return false;
      mob->takeDamage( mob->getHp(), false );
    }
    for( int i = 0; i < 20 && pack->getStatus() != Encounter::EncounterStatus::SUCCESS; ++i )
    {
      clock.advance( 100 );
      auto now = Common::Util::getTimeMs();
      tasks.update( now );
      scripts.onInstanceUpdate( area, now );
      dungeon.update( now );
    }
    return pack->getStatus() == Encounter::EncounterStatus::SUCCESS;
  };
  // Move only the leader across the threshold, inside the 30-yalm regroup distance.
  auto crossDoor = [&]( Common::Vector3 center, bool alongX = false ) {
    // The test skips travel between rooms. Assemble the party on the approach side first.
    const auto approach = center + ( alongX ? Common::Vector3{ 4, 0, 0 } : Common::Vector3{ 0, 0, 4 } );
    owner->setPos( approach, false );
    rideLift( *owner, approach );
    for( float side : { 4.f, -4.f, 4.f, -4.f } )
    {
      owner->setPos( center + ( alongX ? Common::Vector3{ side, 0, 0 } : Common::Vector3{ 0, 0, side } ), false );
      for( int i = 0; i < 10; ++i )
      {
        clock.advance( 100 );
        OfflineParty::update( *owner, Common::Util::getTimeMs() );
      }
      for( unsigned slot = 0; slot < 3; ++slot )
      {
        auto member = OfflineParty::find( FIRST_COMPANION_ID + slot );
        if( !member )
          return false;
        auto offset = member->getPos() - center;
        if( ( alongX ? offset.x : offset.z ) * side <= 0.f ||
            Common::Util::distance( member->getPos(), owner->getPos() ) > 8.f )
        {
          Logger::error( "Darkhold door {},{} side {} companion {} offset {},{},{}", center.x, center.z,
                         side, slot, offset.x, offset.y, offset.z );
          return false;
        }
      }
    }
    Logger::info( "Darkhold party crossed door at {},{} in both directions", center.x, center.z );
    return true;
  };
  struct Pull { const char* key; uint32_t layout; };
  const auto content = area.getInstanceContentId();
  std::vector< Pull > pulls;
  if( content == 20007 )
    pulls = { { "Rhitahtyn", 4267191 } };
  else if( content == 20002 )
    pulls = { { "Titan", 4039257 } };
  else if( content == 20003 )
    pulls = { { "Garuda", 4246177 } };
  else if( content == 9 )
    pulls = { { "Teratotaur", 4002742 }, { "FirstSeal", 4002765 }, { "TempleGuardian", 4002814 },
              { "WealthSeal", 4002824 }, { "AetherSeal", 4002827 }, { "Judgment", 4003473 }, { "Adjudicator", 4003478 } };
  else if( content == 6 )
  {
    if( !use( "Tinykey" ) || !use( "Lockeddoor" ) )
      return false;
    pulls = { { "Claviger", 3633770 }, { "StewardAndJester", 3633631 }, { "Sentry", 3633689 }, { "Amandine", 3632938 } };
  }
  else if( content == 8 )
  {
    owner->setPos( { 20.643f, 7.106f, 27.791f }, false );
    area.onTalk( *owner, 0x00190001, 4000399 );
    if( !use( "RunstopHeadgate" ) )
      return false;
    pulls = { { "Pelican", 3992765 }, { "InfernoDrake", 4102301 }, { "Hellbender", 3997806 }, { "Aiatar", 3977791 } };
  }
  else if( content == 12 )
  {
    if( !clearPack( "FirstSands", { 4270024, 4270026, 4270028, 4270030 } ) ||
        !shift( "Shiftingsands", { 103.f, -3.f, 171.f } ) ||
        !clearPack( "SecondSands", { 4270054, 4270055, 4270056 } ) ||
        !shift( "Shiftingsands_1", { 14.f, 0.f, 124.f } ) ||
        !clearPack( "Tunnel", { 4270080, 4270081, 4270083, 4270110, 4270112, 4270114 } ) )
      return false;
    pulls = { { "Princess", 4272307 }, { "GiantTunnelWorm", 4090078 }, { "Chimera", 4090098 } };
  }
  else if( content == 13 )
  {
    if( !clearPack( "DeepCells", { 4000416, 4000417, 4000420, 4000422, 4000446, 4000475 } ) ||
        !terminal( "MagitekterminalI" ) || dungeon.isCurrentObjective( "MagitekterminalI" ) )
      return false;

    // Approach the optional door and the Gullet after terminal I.
    if( !crossDoor( { 80.f, 0.6f, 160.f } ) || !crossDoor( { 144.f, -7.45f, 160.f } ) )
      return false;
    // The corridor Eye pulses without acquiring a target or binding an encounter.
    auto patrol = area.getActiveBNpcByLayoutId( 4000401 );
    auto insideMember = OfflineParty::find( FIRST_COMPANION_ID + 1 );
    auto outsideMember = OfflineParty::find( FIRST_COMPANION_ID + 2 );
    if( !patrol || !patrol->hasStatusEffect( 325 ) || !insideMember || !outsideMember || patrol->hateListGetHighest() )
      return false;
    const auto saved = patrol->getPos();
    const auto origin = owner->getPos();
    patrol->setPos( origin, false );
    const bool addRange = !owner->isInRangeSet( patrol );
    if( addRange )
    {
      owner->addInRangeActor( patrol );
      patrol->addInRangeActor( owner );
    }
    tank->Chara::setPos( origin + Common::Vector3{ 2.f, 0.f, 0.f }, false );
    insideMember->Chara::setPos( origin + Common::Vector3{ -3.f, 0.f, 0.f }, false );
    outsideMember->Chara::setPos( origin + Common::Vector3{ 38.f, 0.f, 0.f }, false );
    for( const auto& member : { owner, tank, insideMember, outsideMember } )
      member->resetHp();
    if( !actions.handleTargetedAction( *patrol, 1114, patrol->getId(), 0, 1001 ) )
      return false;
    tasks.update( Common::Util::getTimeMs() );
    clock.advance( 2000 );
    tasks.update( Common::Util::getTimeMs() );
    auto lost = []( const auto& member ) { return member->getMaxHp() - member->getHp(); };
    Logger::info( "Corridor Eye HP losses leader {}, tank {}, nearby {}, outside {}", lost( owner ), lost( tank ), lost( insideMember ), lost( outsideMember ) );
    if( lost( owner ) != 1001 || lost( tank ) != 1001 || lost( insideMember ) != 1001 || lost( outsideMember ) ||
        !patrol->hasStatusEffect( 325 ) || patrol->hateListGetHighest() )
      return false;
    if( addRange )
    {
      patrol->removeInRangeActor( *owner );
      owner->removeInRangeActor( *patrol );
    }
    patrol->setPos( saved, false );
    for( const auto& member : { owner, tank, insideMember, outsideMember } )
      member->resetHp();
    rideLift( *owner, origin );
    if( !clearPack( "GrandHall", { 4000470, 4000472, 4000635, 4000636, 4333771, 4333773 } ) ||
        !terminal( "MagitekterminalIII" ) || !terminal( "MagitekterminalIV" ) ||
        dungeon.isCurrentObjective( "MagitekterminalIII" ) || dungeon.isCurrentObjective( "MagitekterminalIV" ) ||
        !dungeon.getCheckpoint() || Common::Util::distance( *dungeon.getCheckpoint(), { 83.f, -10.f, 106.f } ) > 0.1f ||
        !crossDoor( { 96.f, -7.5f, 112.75f }, true ) )
      return false;
    pulls = { { "AllSeeingEye", 70001301 }, { "Taulurd", 70001302 }, { "Batraal", 70001303 } };
  }
  else if( content == 5 )
  {
    if( !shift( "Shortcut", { 37.f, -9.f, 4.f } ) )
      return false;
    pulls = { { "Locksmith", 4021158 }, { "Coincounter", 3757607 }, { "MiserSMistress", 3748961 } };
  }
  else if( content == 11 )
    pulls = { { "ChudoYudo", 4000969 }, { "Koshchei", 4240164 }, { "Isgebind", 4001014 } };
  else if( content == 15 )
  {
    if( !clearPack( "Searchlights", { 4324045, 4324046, 4248341, 4248336 } ) )
      return false;
    pulls = { { "BlackEft", 4248226 }, { "WestSupply", 4324134 }, { "EastSupply", 4324108 },
              { "Vanguard", 4248840 }, { "Rubricatus", 4249473 }, { "MagitekArmor", 4249676 }, { "Livia", 4302710 } };
  }
  else if( content == 16 )
  {
    if( !clearPack( "Cohort", { 4325116, 4325120, 4325119 } ) )
      return false;
    pulls = { { "Colossus", 4304853 }, { "Nero", 4305469 }, { "Gaius", 4305650 },
              { "Ultima", 4305689 }, { "UltimaReborn", 4305719 }, { "Lahabrea", 4305720 } };
  }
  else if( content == 10 )
  {
    if( !shift( "Shortcut", { 125.f, -12.f, 110.f } ) )
      return false;
    pulls = { { "KeeperOfHalidom", 4084017 }, { "GiantBavarois", 4084019 }, { "TonberryKing", 4084028 } };
  }
  else if( content == 14 )
  {
    if( !shift( "Shortcut", { -39.f, 0.f, 0.f } ) )
      return false;
    pulls = { { "Psycheflayer", 3995259 }, { "DemonWall", 3995506 }, { "Anantaboga", 3995394 } };
  }
  else if( content == 17 )
  {
    if( !shift( "Shortcut", { 42.f, 30.f, -55.f } ) )
      return false;
    pulls = { { "SymondTheUnsinkable", 4378133 }, { "Zu", 4378134 }, { "Tyrant", 4390603 }, { "Siren", 4378135 } };
  }
  else if( content == 26 )
  {
    pulls = { { "BelahdianKnights", 70002630 }, { "CrackedFacer", 70002633 }, { "TempleFoxes", 70002636 },
              { "Camptotaur", 70002639 }, { "DamagedAdjudicator", 4893332 }, { "TempleMites", 70002642 },
              { "FirstHead", 70002645 }, { "DesertVipers", 70002648 }, { "SecondHead", 70002651 },
              { "SabotenderEmperatriz", 4893336 }, { "TombRaiders", 70002654 }, { "TempleMummies", 70002657 },
              { "BurialChamber", 70002659 }, { "QarnGuardian", 70002662 }, { "SouthKnights", 70002663 },
              { "NorthKnights", 70002665 }, { "VicegerentToTheWarden", 4893337 } };
  }
  else if( content == 28 )
  {
    pulls = { { "Shallows", 70002850 }, { "DrownedCrew", 70002853 }, { "Boatswain", 70002856 },
              { "SpelaeanSlugs", 70002858 }, { "Karlabos", 4887906 }, { "Piranu", 70002861 },
              { "CaveCrabs", 70002864 }, { "DrownedWench", 70002867 }, { "DrownedCourtesans", 70002870 },
              { "CaptainMadison", 4888017 }, { "Topman", 70002873 }, { "Reavers", 70002875 },
              { "Deckhands", 70002878 }, { "Haerstymm", 70002881 }, { "Kraken", 4888166 } };
  }
  else if( content == 27 )
  {
    pulls = { { "Snowdrift", 70002701 }, { "FrozenPass", 70002704 }, { "Wandil", 70002712 },
              { "Icecutters", 70002713 }, { "Frostbound", 70002716 }, { "Yeti", 70002727 },
              { "Icebound", 70002728 }, { "Oblivion", 70002731 }, { "Fenrir", 70002743 } };
  }
  else if( content == 25 )
  {
    if( !shift( "Shortcut", { -48.f, -4.f, 32.f } ) )
      return false;
    pulls = { { "Gorynich", 9250003 }, { "CucaFera", 9250002 }, { "Giruveganaus", 9250001 } };
  }
  else if( content == 24 )
  {
    if( !shift( "Shortcut", { 47.f, 16.4f, 108.f } ) )
      return false;
    pulls = { { "Liavinne", 4746722 }, { "SpareBody", 4752990 }, { "EddaPureheart", 4753366 } };
  }
  else if( content == 23 )
  {
    if( !shift( "Shortcut", { 208.f, 65.f, -26.f } ) )
      return false;
    pulls = { { "Sasquatch", 4685196 }, { "Sjoorm", 4685199 }, { "KrakenSArm", 4724958 } };
  }
  else if( content == 22 )
  {
    if( !shift( "Shortcut", { 88.f, 42.8f, -46.f } ) )
      return false;
    pulls = { { "DecayingGourmand", 4577658 }, { "Arioch", 4619009 }, { "Diabolos", 4579347 } };
  }
  else if( content == 21 )
  {
    if( !shift( "Shortcut", { -83.f, -10.f, -95.f } ) )
      return false;
    pulls = { { "Pyracmon", 4600222 }, { "Catoblepas", 4600223 }, { "MumuepoTheBeholden", 4620363 } };
  }
  else if( content == 20 )
  {
    if( !shift( "Shortcut", { 111.f, -2.5f, -30.f } ) )
      return false;
    pulls = { { "IlluminatiCommander", 4598120 }, { "MagitekVangobGIii", 4598126 }, { "GobmachineGVi", 4599073 } };
  }
  else if( content == 19 )
  {
    if( !shift( "Shortcut", { 22.f, 17.f, 0.f } ) )
      return false;
    pulls = { { "ManorJester", 4498540 }, { "Ash", 4505862 }, { "Halicarnassus", 4509150 } };
  }
  else if( content == 18 )
  {
    if( !shift( "Shortcut", { 77.f, -12.f, -81.f } ) )
      return false;
    pulls = { { "HecatoncheirMastermind", 4497410 }, { "Gogmagolem", 4498668 }, { "Ouranos", 4507086 } };
  }
  else
    pulls = { { "FirstCoeurl", 3642541 }, { "SecondCoeurl", 3642543 }, { "Graffias", 3446839 } };
  for( const auto& pull : pulls )
  {
    if( content == 15 )
    {
      if( pull.layout == 4248226 && ( !use( "Searchlightterminal_1" ) || !use( "Searchlightterminal" ) ) )
        return false;
      if( pull.layout == 4324134 && ( !shift( "Disposalchute", { -11.41047f, 56.64697f, 205.5136f } ) || !use( "Searchlightterminal_2" ) ) )
        return false;
      auto travel = [&]( int ticks ) {
        for( int i = 0; i < ticks; ++i )
        {
          clock.advance( 100 );
          dungeon.update( Common::Util::getTimeMs() );
        }
      };
      if( pull.layout == 4324108 && !use( "Incendiary#37" ) )
        return false;
      if( pull.layout == 4248840 &&
          ( !use( "Incendiary#37_1" ) || !use( "Unstablepaneling_1" ) || !use( "Unstablepaneling" ) ) )
        return false;
      if( pull.layout == 4249473 )
      {
        if( !use( "Imperialidentificationkey_1" ) || !clearPack( "Secutor", { 4249191 } ) )
          return false;
        travel( 850 );
        if( !use( "Searchlightterminal_3" ) )
          return false;
      }
      if( pull.layout == 4249676 )
        travel( 1250 );
      if( pull.layout == 4249676 &&
          ( !use( "Imperialidentificationkey" ) || !use( "Magitekterminal" ) || !use( "Magitekterminal_1" ) ||
            !use( "Searchlightterminal_5" ) || !use( "Searchlightterminal_4" ) ||
            !use( "MarkXLIIIantiaircraftcannon_2", true ) || !use( "MarkXLIIIantiaircraftcannon", true ) ||
            !use( "MarkXLIIIantiaircraftcannon_1", true ) || !use( "MarkXLIIIantiaircraftcannon_2", true ) ||
            !use( "MarkXLIIIantiaircraftcannon", true ) || !use( "MarkXLIIIantiaircraftcannon_1" ) ) )
        return false;
      if( pull.layout == 4249676 )
        travel( 20 );
    }
    if( content == 26 )
    {
      if( pull.layout == 70002663 && !shift( "Magickedpedestal", { 70, -18, 30 } ) )
        return false;
      if( pull.layout == 70002665 && !shift( "Magickedpedestal_2", { 70, -18, -30 } ) )
        return false;
      if( pull.layout == 4893337 && !shift( "Magickedpedestal_1", { 105, -4, 0 } ) )
        return false;
    }
    auto fight = area.getEncounter( pull.key );
    if( !fight )
      return false;
    auto boss = fight->getBNpc( pull.layout );
    if( !boss )
      return false;
    // Approach Aiatar from the entrance side, leaving space for the party to land.
    const auto offset = pull.layout == 3977791 ? -11.f : pull.layout == 4753366 ? -9.f : -3.f;
    owner->setPos( boss->getPos() + Common::Vector3{ offset, 0, 0 }, false );
    // Corridors are skipped. Move the entire group before proximity aggro runs.
    rideLift( *owner, owner->getPos() );
    if( const auto intro = dutyBossIntro( content, pull.key, &pull == &pulls.back() ); intro.movie )
    {
      // The client returns the arena movie before the pull. Leaving scene
      // three open keeps the entire offline party waiting through the fight.
      dungeon.update( Common::Util::getTimeMs() );
      const auto director = area.getDirectorId();
      if( owner->isInCutscene() )
      {
        Logger::info( "Duty {} boss {} returned scene 3 for movie {}", content, pull.key, intro.movie );
        events.handleReturnEventScene( *owner, director, 3, 0, 1, { 0 } );
        events.checkEvent( *owner, director );
      }
      if( owner->isOccupiedByEvent() )
        return false;
    }
    fight->onEnterRange( owner );
    if( content == 20002 && ( boss->getHp() != 26070 || boss->getMaxHp() != 26070 ) )
      return false;
    bool westwindFire = false, westwindWarning = false, westwindImpact = false;
    bool optioRampart = false, optioFightOrFlight = false;
    if( content == 20007 && ( boss->getHp() != 140279 || boss->getMaxHp() != 140279 ) )
      return false;
    if( content == 20003 && ( boss->getHp() != 47300 || boss->getMaxHp() != 47300 ) )
      return false;
    bool tanked = false, poison = false, sealed = false, web = false, lamps = false, pools = false;
    if( content == 8 && boss->getMaxHp() != ( pull.layout == 3992765 ? 18054u : pull.layout == 3977791 ? 33099u : 19558u ) )
      return false;
    bool dragonBreath = false, toxicVomit = false;
    bool iceSpikes = false, stoneskin = false;
    bool heartGaol = false, laterGaol = false, sepulchre = false, weight = false, doom = false;
    unsigned finalSlide = 0, nextSlide = 0, slideBlockedMs = 0;
    Action::ActionPtr garudaTransition;
    bool blasted = false;
    bool eyeLight = false;
    std::set< uint32_t > killed;
    std::set< uint32_t > checkedSpawnHp;
    std::set< uint32_t > vigilCannons;
    std::set< uint32_t > shieldCrystals;
    std::set< uint32_t > ledgeSlaves, eyeAdds;
    std::map< uint32_t, unsigned > valeOpener, imperialOpener;
    bool magitekField = false;
    Action::ActionPtr lastDust;
    unsigned dustStart = 0;
    bool dustPair = false, cleansed = false, germinate = false;
    bool pitch = false, damageUp = false, doubleSmash = false, elbowDrop = false;
    bool cursedGaze = false, dreadGaze = false, shieldRepeat = false, finalDesolation = false;
    unsigned lastDesolation = 0;
    Action::ActionPtr previousDesolation;
    auto checkSpawnHp = [&]( const Entity::BNpcPtr& mob, uint32_t expected ) {
      if( !mob || !checkedSpawnHp.insert( mob->getId() ).second )
        return true;
      return mob->getMaxHp() == expected && ( !mob->isAlive() || mob->getHp() == expected );
    };
    std::map< uint32_t, unsigned > halataliCasts;
    bool manawall = false, gloam = false, rescued = false;
    unsigned boundAt = 0;
    bool devoured = false, freed = false, flakes = false, transit = false;
    bool wrongPair = false, exposed = false;
    bool fed = false, hunger = false, sheltered = false, breachSeen = false, crossing = false, storm = false;
    std::map< uint32_t, unsigned > islandCasts, cryptCasts, keepCasts, snowCasts;
    bool covered = false, snowball = false, launched = false;
    Action::ActionPtr northerlies;
    std::map< uint32_t, unsigned > hardCasts;
    unsigned needleCasts = 0, corePhases = 0;
    Action::ActionPtr lastNeedles;
    if( content == 26 )
    {
      const auto hp = pull.layout == 4893332 ? 339166 : pull.layout == 4893336 ? 59699 :
                      pull.layout == 4893337 ? 160096 : 0;
      if( hp && !checkSpawnHp( boss, hp ) )
        return false;
    }
    if( content == 28 )
    {
      const auto hp = pull.layout == 4887906 ? 123287 : pull.layout == 4888017 ? 99452 :
                      pull.layout == 4888166 ? 141261 : 0;
      if( hp && !checkSpawnHp( boss, hp ) )
        return false;
    }
    if( content == 27 )
    {
      const auto hp = pull.layout == 70002712 ? 105564 : pull.layout == 70002727 ? 208350 :
                      pull.layout == 70002743 ? 147234 : 0;
      if( hp && !checkSpawnHp( boss, hp ) )
        return false;
    }
    bool shield = false, twinJoined = false, shot = false;
    if( content == 25 && !checkSpawnHp( boss, pull.layout == 9250003 ? 72283 : pull.layout == 9250002 ? 175847 : 80673 ) )
      return false;
    bool pursued = false, arrowClear = false, intercepted = false, veil = false, groom = false;
    if( content == 24 && !checkSpawnHp( boss, pull.layout == 4746722 ? 66727 : pull.layout == 4752990 ? 71727 : 126676 ) )
      return false;
    if( content == 23 && !checkSpawnHp( boss, pull.layout == 4685196 ? 61088 : pull.layout == 4685199 ? 66171 : 6889 ) )
      return false;
    std::map< uint32_t, unsigned > cityCasts;
    if( content == 22 )
    {
      if( !checkSpawnHp( boss, pull.layout == 4577658 ? 73450 : pull.layout == 4619009 ? 2889 : 106980 ) )
        return false;
      if( pull.layout == 4619009 && fight->getBNpc( 4578116 ) )
        return false;
    }
    if( content == 21 )
    {
      if( !checkSpawnHp( boss, pull.layout == 4600222 ? 66672 : pull.layout == 4600223 ? 55560 : 7778 ) )
        return false;
      if( pull.layout == 4620363 && ( fight->getBNpc( 4600224 ) || fight->getBNpc( 4620368 ) ) )
        return false;
    }
    unsigned copperStart = 0, waymakerHits = 0;
    auto previousHp = boss->getHp();
    std::map< uint32_t, unsigned > copperOpener;
    if( content == 20 && !checkSpawnHp( boss, pull.layout == 4598120 ? 56976 : pull.layout == 4598126 ? 58893 : 52948 ) )
      return false;
    if( content == 19 && !checkSpawnHp( boss, pull.layout == 4498540 ? 61116 : pull.layout == 4505862 ? 66672 : 88896 ) )
      return false;
    if( content == 18 && !checkSpawnHp( boss, pull.layout == 4497410 ? 50059 : pull.layout == 4498668 ? 209989 : 107175 ) )
      return false;
    unsigned pharosStart = 0;
    std::map< uint32_t, unsigned > pharosOpener;
    std::vector< unsigned > stormStarts;
    Action::ActionPtr previousStorm;
    bool sirenUntargetable = false, sirenCadenza = false, sirenLunge = false;
    bool broodRage = false, hatchling = false;
    if( content == 17 && !checkSpawnHp( boss, pull.layout == 4378133 ? 58032 : pull.layout == 4378134 ? 53559 :
                                               pull.layout == 4390603 ? 25502 : 76533 ) )
      return false;
    std::map< uint32_t, unsigned > keepOpener, laneStarts;
    bool wallAdvanced = false, rearCone = false;
    if( content == 14 && !checkSpawnHp( boss, pull.layout == 3995259 ? 55004 : pull.layout == 3995506 ? 52004 : 81395 ) )
      return false;
    std::map< uint32_t, unsigned > palaceOpener;
    bool sharpened = false, knifeSpent = false, grudgeCharged = false, rancorSpent = false;
    unsigned firstFire = 0;
    bool repeatedFire = false;
    if( content == 10 && !checkSpawnHp( boss, pull.layout == 4084017 ? 55004 : pull.layout == 4084019 ? 48892 : 65644 ) )
      return false;
    if( content == 6 )
    {
      const auto hp = pull.layout == 3633770 ? 17904 : pull.layout == 3633631 ? 7385 :
                      pull.layout == 3633689 ? 8952 : 13204;
      if( !checkSpawnHp( boss, hp ) || ( pull.layout == 3633631 &&
          ( !fight->getBNpc( 3633633 ) || !checkSpawnHp( fight->getBNpc( 3633633 ), 8116 ) ) ) )
        return false;
    }
    if( content == 12 && !checkSpawnHp( boss, pull.layout == 4272307 ? 21700 : pull.layout == 4090078 ? 32550 : 49600 ) )
      return false;
    if( content == 11 && !checkSpawnHp( boss, pull.layout == 4000969 ? 33433 : pull.layout == 4240164 ? 34903 : 51436 ) )
      return false;
    if( content == 13 && !checkSpawnHp( boss, pull.layout == 70001301 ? 40850 : pull.layout == 70001302 ? 38700 : 53750 ) )
      return false;
    if( content == 5 && !checkSpawnHp( boss, pull.layout == 4021158 ? 53394 : pull.layout == 3757607 ? 55538 : 67513 ) )
      return false;
    if( content == 1 && !checkSpawnHp( boss, pull.layout == 3446839 ? 10948 : 6545 ) )
      return false;
    if( content == 15 )
    {
      const auto hp = pull.layout == 4324134 || pull.layout == 4324108 ? 12917u :
                      pull.layout == 4248226 ? 65699u : pull.layout == 4248840 || pull.layout == 4249473 ? 87590u :
                      pull.layout == 4249676 ? 23890u : 131399u;
      if( !checkSpawnHp( boss, hp ) )
        return false;
    }
    else if( content == 16 )
    {
      const auto hp = pull.layout == 4304853 ? 69450u : pull.layout == 4305469 ? 125010u :
                      pull.layout == 4305650 ? 157679u : pull.layout == 4305689 ? 262798u :
                      pull.layout == 4305719 ? 175208u : 87673u;
      if( !checkSpawnHp( boss, hp ) )
        return false;
    }
    std::map< uint32_t, Entity::BNpcPtr > adds;
    const auto firstBird = fight->getBNpc( 4102269 );
    bool whistled = false, bangToss = false;
    Action::ActionPtr previousVoice;
    unsigned lastVoice = 0, voices = 0;
    std::map< uint32_t, unsigned > manorHardOpener;
    unsigned crosses = 0, firstCannon = 0, firstToss = 0, carpets = 0;
    bool surge = false, immune = false;
    std::set< uint32_t > bombs, detonating;
    unsigned lanceCount = 0, blades = 0, rains = 0;
    Action::ActionPtr previousRain;
    unsigned elapsed = 0;
    // Soulstone recovery and Aiatar's healing can extend these minimum-level pulls.
    const bool qarnBoss = pull.layout == 4002742 || pull.layout == 4002814 || pull.layout == 4003478;
    const bool cutterBoss = pull.layout == 4272307 || pull.layout == 4090078 || pull.layout == 4090098;
    const unsigned limit = ( content == 15 || content == 16 ) ? 1200000 :
                           ( content == 10 || content == 14 || content == 17 || content == 18 || content == 19 || content == 20 || content == 21 || content == 22 || content == 23 || content == 24 || content == 25 || content == 27 || content == 26 || content == 28 || content == 13 || content == 5 || content == 20007 ) ? 720000 :
                           ( content == 20002 || content == 20003 || content == 11 || pull.layout == 3977791 || qarnBoss || cutterBoss ) ? 480000 : 240000;
    unsigned firstPair = 0, soloVerges = 0;
    bool secondPair = false, clap = false, grit = false, rockslide = false, pulse = false, vergeLine = false;
    std::map< uint32_t, unsigned > stunnedSince;
    for( ; elapsed < limit && fight->getStatus() != Encounter::EncounterStatus::SUCCESS; elapsed += 100 )
    {
      clock.advance( 100 );
      auto now = Common::Util::getTimeMs();
      tasks.update( now );
      if( auto nav = area.getNaviProvider() )
        nav->update( 0.1f );
      for( auto layout : { 3656529, 3656507, 3862492, 3656506, 3656508, 3656509, 3877515, 3632946, 3632947, 3632940, 3632944, 3632945,
                           4102303, 4107077, 3977798, 4145900, 4249552, 4002746, 70000901, 4312326,
                           4003474, 4003475, 4003480, 4295752, 4323645, 4323648, 4323653, 4323654,
                           4272313, 4272314, 4272315, 70001304, 70001305, 70001306, 70001307, 70001308,
                           70001310, 70001311, 70001312, 70001313, 70001314, 70001315, 70001316, 70001317, 4236602, 4236603, 4236604, 4267197, 4267200 } )
        if( auto add = fight->getBNpc( layout ) )
        {
          if( content == 20007 )
          {
            if( !checkSpawnHp( add, 24057 ) )
              return false;
            optioRampart |= add->hasStatusEffect( 71 );
            optioFightOrFlight |= add->hasStatusEffect( 76 );
          }
          if( content == 12 && layout >= 4272313 && layout <= 4272315 && !checkSpawnHp( add, layout == 4272313 ? 2480 : layout == 4272315 ? 232 : 1500 ) )
            return false;
          if( content == 20002 && ( layout == 4145900 || layout == 4249552 ) &&
              !checkSpawnHp( add, layout == 4145900 ? 5332 : 592 ) )
            return false;
          if( content == 9 )
          {
            const auto hp = layout == 4312326 ? 7061 : layout == 4003480 ? 574 :
                            layout == 4002746 || layout == 70000901 ? 510 :
                            layout == 4003474 || layout == 4003475 ? 2732 : 446;
            if( add->getMaxHp() != hp )
              return false;
            if( layout == 4002746 && adds[ layout ] != add )
            {
              if( !firstPair )
                firstPair = elapsed;
              else if( !secondPair )
              {
                if( elapsed - firstPair < 44900 || elapsed - firstPair > 45200 )
                  return false;
                secondPair = true;
              }
            }
            if( layout == 4295752 && adds[ layout ] != add )
              ++soloVerges;
            if( auto cast = add->getCurrentAction(); cast && add->getBNpcBaseId() == 1757 )
            {
              const bool pulsePhase = layout == 4295752 && soloVerges == 3;
              if( cast->getId() != ( pulsePhase ? 930 : 929 ) )
                return false;
              pulse |= pulsePhase;
              vergeLine |= !pulsePhase;
            }
          }
          if( content == 8 && !checkSpawnHp( add, layout == 4102303 ? 6018 : layout == 4107077 ? 501 : 10030 ) )
            return false;
          if( content == 6 && !checkSpawnHp( add, layout == 3632945 ? 1119 : layout >= 3632946 ? 630 : 1135 ) )
            return false;
          if( content == 1 && !checkSpawnHp( add, layout == 3877515 ? 1338 : pull.layout == 3642543 ? 490 : 700 ) )
            return false;
          if( content == 13 )
          {
            if( layout >= 4236602 && layout <= 4236604 )
            {
              if( !checkSpawnHp( add, 4300 ) )
                return false;
              shieldCrystals.insert( layout );
            }
            else if( layout >= 70001304 && layout <= 70001307 )
            {
              if( !add->hasFlag( Entity::Untargetable ) || !checkSpawnHp( add, 645000 ) )
                return false;
              ledgeSlaves.insert( layout );
            }
            else if( layout >= 70001310 && layout <= 70001317 )
            {
              if( !checkSpawnHp( add, 1290 ) )
                return false;
              eyeAdds.insert( layout );
            }
            else if( layout == 70001308 )
            {
              if( !checkSpawnHp( add, 2150 ) )
                return false;
              pitch = true;
            }
          }
          adds[ layout ] = add;
        }
      std::vector< Entity::BNpcPtr > mobs;
      for( auto& [ id, mob ] : area.getBNpcs() )
        // Long-duty bosses and respawning wave adds can move or cast beyond
        // the simulated player's 40-yalm update radius. Keep ticking them.
        if( mob->isAlive() && ( Common::Util::distance( mob->getPos(), owner->getPos() ) < 40.f ||
            ( ( content == 11 || content == 13 || content == 18 || content == 19 || content == 20 || content == 21 || content == 22 || content == 23 || content == 24 || content == 25 || content == 27 || content == 26 || content == 28 || content == 20007 ) && fight->getBNpc( mob->getLayoutId() ) == mob ) ||
            ( ( content == 15 || content == 16 ) &&
              ( fight->getBNpc( mob->getLayoutId() ) == mob || fight->isSpawnedParticipant( *mob ) ) ) ) )
          mobs.push_back( mob );
      for( auto& mob : mobs )
      {
        if( content == 5 && ( mob->getBNpcBaseId() == 1468 || mob->getBNpcBaseId() == 1467 ) &&
            fight->isSpawnedParticipant( *mob ) )
        {
          if( auto cast = mob->getCurrentAction(); cast && cast->getId() == 1040 )
            germinate = true;
          if( ( mob->getBNpcBaseId() == 1467 && mob->getAutoAttackId() != 1041 ) ||
              !checkSpawnHp( mob, mob->getBNpcBaseId() == 1468 ? 492 : 808 ) )
            return false;
          adds[ mob->getId() ] = mob;
        }
        if( content == 12 && mob->getBNpcBaseId() == 1609 && fight->isSpawnedParticipant( *mob ) )
        {
          if( mob->getMaxHp() != 232 )
            return false;
          adds[ mob->getId() ] = mob;
        }
        if( content == 20003 && mob->getBNpcNameId() == 1647 && fight->isSpawnedParticipant( *mob ) )
        {
          if( !checkSpawnHp( mob, 215 ) )
            return false;
          adds[ mob->getId() ] = mob;
        }
        if( ( content == 10 || content == 14 || content == 15 || content == 16 || content == 17 || content == 18 || content == 19 || content == 20 || content == 21 || content == 22 || content == 23 || content == 24 || content == 25 || content == 27 || content == 26 || content == 28 ) && mob != boss &&
            ( fight->isSpawnedParticipant( *mob ) || fight->getBNpc( mob->getLayoutId() ) == mob ) )
        {
          if( content == 20 )
          {
            const auto layout = mob->getLayoutId();
            const auto hp = pull.layout == 4598120 ? 4528u : layout == 4621514 ? 1u :
                            pull.layout == 4598126 ? 2166u : layout == 4621581 ? 1805u : layout == 4621582 ? 5556u : 7195u;
            if( !checkSpawnHp( mob, hp ) )
              return false;
          }
          if( content == 25 )
          {
            const auto base = mob->getBNpcBaseId();
            const auto hp = base == 2999 ? 1527u : base == 2996 ? 1389000u : base == 3008 ? 47670u :
                            base == 3001 || base == 3002 ? 5556u : 40892u;
            // The guns can hit Sordes on the same tick as its arrival.
            if( mob->getMaxHp() != hp || ( base != 3001 && base != 3002 && !checkSpawnHp( mob, hp ) ) )
              return false;
          }
          if( content == 24 )
          {
            const auto base = mob->getBNpcBaseId();
            const auto hp = base == 3048 ? 777u : base == 3049 ? 444u : base == 3054 ? 5556u :
                            base == 3056 ? 1166u : base == 3060 ? 4000u : 2778u;
            if( !checkSpawnHp( mob, hp ) )
              return false;
          }
          if( content == 23 )
          {
            const auto base = mob->getBNpcBaseId();
            const auto hp = base == 2969 ? 1611u : base == 2972 ? 6889u : base == 2971 ? 18307u :
                            base == 2970 ? 277800u : 2778u;
            if( !checkSpawnHp( mob, hp ) )
              return false;
          }
          if( content == 22 )
          {
            const auto layout = mob->getLayoutId();
            const auto expected = layout == 70002201 ? 3111u : layout == 4578116 ? 64838u :
                                  layout == 4635164 ? 2889u : layout == 4618278 ? 1u : 277800u;
            if( !checkSpawnHp( mob, expected ) || ( layout == 4578116 && boss->isAlive() ) )
              return false;
          }
          if( content == 21 )
          {
            const auto layout = mob->getLayoutId();
            const auto hp = layout == 4620352 ? 4000u : layout == 70002101 ? 6945u : layout == 4620364 ? 6111u :
                            layout == 4600224 ? 29169u : layout == 4620368 ? 34030u : 5556u;
            if( !checkSpawnHp( mob, hp ) )
              return false;
            if( layout == 4600224 || layout == 4620368 )
              for( unsigned rival = 4620363; rival <= 4620366; ++rival )
                if( auto npc = fight->getBNpc( rival ); npc && npc->isAlive() )
                  return false;
          }
          if( content == 19 )
          {
            const auto layout = mob->getLayoutId();
            const auto hp = pull.layout == 4498540 ? 688u : layout == 4505866 ? 4305u :
                            ( layout == 4505872 || layout == 4509154 ) ? 8611u : layout == 4509151 ? 22388u : 10332u;
            if( !checkSpawnHp( mob, hp ) )
              return false;
          }
          adds[ mob->getLayoutId() ] = mob;
        }
        if( !owner->isInRangeSet( mob ) )
        {
          owner->addInRangeActor( mob );
          mob->addInRangeActor( owner );
        }
        mob->update( now );
      }
      const auto breach = dungeon.earthbreak();
      scripts.onInstanceUpdate( area, now );
      dungeon.update( now );
      if( pull.layout == 4249676 && boss->isAlive() && !owner->hasAction() )
      {
        // Model the player fetching a missile and then operating a loaded
        // cannon while the rest of the party keeps fighting.
        const auto previous = owner->getPos();
        if( elapsed % 12000 == 4000 )
        {
          auto rack = area.getEObjByName( elapsed / 12000 % 2 ? "Magitekmissile_1" : "Magitekmissile" );
          owner->setPos( rack->getPos(), false );
          dungeon.interact( *owner, *rack );
        }
        if( elapsed % 12000 >= 8000 )
          for( auto layout : { 4302687, 4302686, 4302689, 4302690 } )
            if( auto gun = fight->getBNpc( layout ); gun && !gun->hasFlag( Entity::Untargetable ) )
            {
              owner->setPos( gun->getPos(), false );
              if( dungeon.startCastrumGun( *owner, gun->getId() ) )
                dungeon.fireCastrumGun( *owner, boss->getPos(), 1 );
              break;
            }
        owner->setPos( previous, false );
      }
      if( pull.layout == 4090078 && breach && !dungeon.earthbreak() && boss->isAlive() )
      {
        const auto offset = owner->getPos() - *breach;
        if( std::hypot( offset.x, offset.z ) <= 14.5f )
        {
          Logger::error( "Earthbreak dodge failed at {} ms", elapsed );
          return false;
        }
      }
      if( content == 13 && pull.layout == 70001301 )
        eyeLight |= owner->hasStatusEffect( 322 );
      if( content == 11 && pull.layout == 4240164 && owner->isAlive() )
      {
        static const std::pair< uint32_t, const char* > lanes[] = {
          { 4240177, "Bertha" }, { 4240179, "Bertha_1" }, { 4240180, "Bertha_2" }
        };
        for( const auto& [ layout, name ] : lanes )
        {
          auto dragon = fight->getBNpc( layout );
          if( !dragon || !dragon->isAlive() || dragon->hasFlag( Entity::PassiveObject ) ||
              vigilCannons.count( layout ) )
            continue;
          auto cast = dragon->getCurrentAction();
          if( !cast || cast->getId() != 1028 )
            continue;
          if( !use( name, true ) || !cast->isInterrupted() || dragon->getCurrentAction() ||
              !dragon->hasFlag( Entity::PassiveObject ) )
            return false;
          vigilCannons.insert( layout );
        }
      }
      if( pull.layout == 3992765 )
      {
        // The entry barrier seals after 15s. Ranged followers need the
        // inside margin during the countdown, while the exit is walkable.
        if( !fight->isLocked() && fight->getStatus() == Encounter::EncounterStatus::ACTIVE &&
            fight->getSafeRadius() != 20.f )
          return false;
        if( elapsed == 1000 && ( !firstBird || firstBird->getMaxHp() != 702 || !fight->getBNpc( 3992822 ) ||
                               !fight->getBNpc( 4127147 ) || fight->getBNpc( 4102260 ) || fight->getBNpc( 4102276 ) ) )
          return false;
        auto bird = fight->getBNpc( 4102269 );
        if( bird && bird != firstBird )
        {
          if( elapsed < 60000 )
            return false;
          whistled = true;
        }
      }
      if( pull.layout == 4102301 )
      {
        auto helper = fight->getBNpc( 4102292 );
        bangToss |= helper && boss->hasStatusEffect( 197 ) && boss->hateListHasActor( helper );
      }
      if( pull.layout == 3633631 && boss->getLayoutId() == 3633631 )
        iceSpikes |= boss->hasStatusEffect( 198 );
      if( pull.layout == 3632938 )
        if( auto sentry = fight->getBNpc( 3632945 ) )
          stoneskin |= sentry->hasStatusEffect( 151 );
      lamps |= dungeon.nearestLamp( owner->getPos() ) != nullptr;
      pools |= !dungeon.toxicPools().empty();
      if( fight->getStatus() == Encounter::EncounterStatus::SUCCESS )
        break;
      if( ( pull.layout == 3633631 || pull.layout == 3997806 ) && !boss->isAlive() )
      {
        boss = fight->getBNpc( pull.layout == 3997806 ? 3977798 : 3633633 );
        if( !boss )
          return false;
        owner->setTargetId( boss->getId() );
      }
      if( elapsed == 2000 )
      {
        auto opener = pull.layout == 3995259 ? fight->getBNpc( 4270171 ) : boss;
        if( !opener )
          return false;
        opener->aggro( owner );
        owner->setTargetId( opener->getId() );
        owner->setStance( Common::Active );
        owner->setAutoattack( true );
      }
      const auto here = owner->getPos();
      auto target = boss;
      if( content == 20002 || content == 20003 || content == 9 || content == 12 || content == 13 || content == 5 ||
          content == 10 || content == 14 || content == 15 || content == 16 || content == 17 || content == 18 || content == 19 || content == 20 || content == 21 || content == 22 || content == 23 || content == 24 || content == 25 || content == 27 || content == 26 || content == 28 )
      {
        for( const auto& [ layout, enemy ] : adds )
          if( ( ( content != 10 && content != 13 && content != 5 && content != 14 && content != 15 && content != 16 &&
                content != 17 && content != 18 && content != 19 && content != 20 && content != 21 && content != 22 && content != 23 && content != 24 && content != 25 && content != 27 && content != 26 && content != 28 ) ||
                ( enemy->isAlive() && !enemy->hasFlag( Entity::Untargetable ) ) ) &&
              ( fight->isPriorityTarget( *enemy ) ||
                // Break the first egg pair deliberately and let later clutches hatch.
                ( content == 17 && ( layout == 4391499 || layout == 4391501 ) ) ||
                ( ( !target->isAlive() || ( content == 28 && target->hasFlag( Entity::Untargetable ) ) ) &&
                  enemy->isAlive() ) ) )
          {
            // Intercept the closest plume instead of chasing the last spawn across the arena.
            if( content != 20003 || target == boss ||
                Common::Util::distance( here, enemy->getPos() ) < Common::Util::distance( here, target->getPos() ) )
              target = enemy;
          }
        if( content == 24 && pull.layout == 4753366 )
        {
          for( const auto& [ id, add ] : adds )
            if( add->getBNpcBaseId() == 3056 && fight->isPriorityTarget( *add ) &&
                ( target == boss || Common::Util::distance( fight->getPos(), add->getPos() ) <
                                   Common::Util::distance( fight->getPos(), target->getPos() ) ) )
              target = add;
        }
        if( content == 23 && pull.layout == 4724958 )
        {
          // Attack the nearest limb and use the actual waterspout between platforms.
          for( auto& [ id, arm ] : adds )
            if( arm->isAlive() && !arm->hasFlag( Entity::Untargetable ) && ( arm->getBNpcBaseId() == 2971 || arm->getBNpcBaseId() == 2972 ) &&
                ( !target->isAlive() || Common::Util::distance( here, arm->getPos() ) < Common::Util::distance( here, target->getPos() ) ) )
              target = arm;
        }
        if( !fight->isCaptive( *owner ) )
          owner->setTargetId( target->getId() );
      }
      const float distance = Common::Util::distance( here, target->getPos() );
      const auto reach = target->getRadius() + 2.5f;
      const bool captive = fight->isCaptive( *owner ) || ( content == 23 &&
                           ( owner->hasStatusEffect( 486 ) || owner->hasStatusEffect( 504 ) ) ) || ( content == 22 &&
                           ( owner->hasStatusEffect( 468 ) || owner->hasStatusEffect( 423 ) ) ) || ( content == 21 &&
                           ( owner->hasStatusEffect( 434 ) || owner->hasStatusEffect( 435 ) ) );
      if( content == 20002 )
      {
        std::set< Entity::GameObjectPtr > party{ owner };
        OfflineParty::addActionTargets( *owner, party, false, false );
        for( const auto& actor : party )
        {
          auto player = actor->getAsPlayer();
          if( !player )
            continue;
          const bool trapped = fight->isCaptive( *player );
          if( trapped != player->hasCondition( Common::PlayerCondition::StatusAffliction20 ) ||
              trapped != player->hasStatusEffect( 292 ) )
            return false;
          if( !trapped )
            continue;
          auto gaol = fight->getBNpc( 4249552 );
          if( !gaol || !player->hasStatusEffectByFlag( Common::StatusEffectFlag::LockMovement ) ||
              !player->hasStatusEffectByFlag( Common::StatusEffectFlag::LockActions ) ||
              Common::Util::distance( player->getPos(), gaol->getPos() ) > 0.1f )
            return false;
        }
        if( auto gaol = fight->getBNpc( 4249552 ); gaol && gaol->isAlive() )
        {
          sepulchre |= gaol->getCurrentAction() && gaol->getCurrentAction()->getId() == 1477;
          if( fight->isCaptive( *tank ) || !fight->isPriorityTarget( *gaol ) ||
              !gaol->hasFlag( Entity::TurningDisabled ) || !gaol->hasFlag( Entity::Immobile ) ||
              gaol->getAgentId() != -1 )
            return false;
          if( killed.count( 4145900 ) )
            laterGaol = true;
          else
            heartGaol = true;
        }
        // A gaol can leave only the current tank eligible for attacks.
        // Landslide must wait for a living non-tank to become available.
        if( nextSlide && elapsed >= nextSlide )
        {
          const auto targets = boss->getHateList();
          const auto highest = boss->hateListGetHighest();
          if( std::none_of( targets.begin(), targets.end(), [&]( const auto& member ) {
                return member && member->isPlayer() && member->isAlive() && member != highest &&
                       !fight->isCaptive( *member );
              } ) )
            slideBlockedMs += 100;
        }
        if( auto cast = boss->getCurrentAction(); cast && cast->getId() == 650 && killed.count( 4145900 ) &&
            ( !finalSlide || elapsed - finalSlide > 3000 ) )
        {
          if( nextSlide && ( elapsed + 600 < nextSlide || elapsed > nextSlide + 900 + slideBlockedMs ) )
          {
            Logger::error( "Landslide at {} ms, expected {} ms, no target for {} ms", elapsed, nextSlide, slideBlockedMs );
            return false;
          }
          // Delays do not shift the next beat of the post-Fury loop.
          nextSlide = ( nextSlide ? nextSlide : elapsed ) + 30100;
          finalSlide = elapsed;
          slideBlockedMs = 0;
        }
        if( auto cast = boss->getCurrentAction(); cast && cast->getId() == 644 )
        {
          auto first = boss->getSubActor( "Weight1" );
          auto second = boss->getSubActor( "Weight2" );
          if( !weight && ( !finalSlide || elapsed - finalSlide < 9900 || elapsed - finalSlide > 11000 ) )
            return false;
          if( cast->isInterrupted() || !killed.count( 4145900 ) || !first || !second || !first->actorId ||
              !second->actorId || first->actorId == second->actorId || !first->pAction ||
              first->pAction->getId() != 973 || !first->pAction->coversPosition( first->pos ) )
            return false;
          weight |= second->pAction && second->pAction->getId() == 973 &&
                    second->pAction->coversPosition( second->pos );
        }
      }
      if( content == 20003 )
      {
        // A stun used to restart Blast and the following Song several times.
        if( garudaTransition && garudaTransition->isInterrupted() )
          return false;
        if( auto cast = boss->getCurrentAction(); cast && cast != garudaTransition &&
            ( cast->getId() == 667 || ( cast->getId() >= 660 && cast->getId() <= 662 ) ) )
        {
          if( cast->getId() == 662 && blasted )
            return false;
          blasted |= cast->getId() == 662;
          garudaTransition = cast;
        }
      }
      // The tank can interrupt Mortal Ray, or the owner can already be on the lit tile.
      doom |= owner->hasStatusEffect( 210 ) ||
              ( boss->getCurrentAction() && boss->getCurrentAction()->getId() == 934 );
      // Simulate the client's steps out of Landslide. Standing still in a
      // server-only test would let the leader ignore client-side knockback.
      auto line = boss->getCurrentAction();
      if( content == 26 )
      {
        if( line && line->getId() == 3105 && line != lastNeedles )
        {
          lastNeedles = line;
          ++needleCasts;
        }
        if( pull.layout == 4893332 )
        {
          if( boss->getHp() == 220457 ) corePhases |= 1;
          if( boss->getHp() == 101749 ) corePhases |= 2;
          if( boss->getHp() == 16958 ) corePhases |= 4;
        }
      }
      if( ( content == 26 || content == 28 ) && line )
        hardCasts.emplace( line->getId(), elapsed );
      if( content == 27 )
      {
        for( const auto& enemy : mobs )
        {
          if( auto cast = enemy->getCurrentAction() )
          {
            snowCasts.emplace( cast->getId(), elapsed );
            if( cast->getId() == 3089 )
              northerlies = cast;
          }
          // A tank can pick up a different member of the linked trash group first.
          tanked |= elapsed >= 8000 && enemy->hateListGetHighest() == tank && pull.layout != 70002712 &&
                    pull.layout != 70002727 && pull.layout != 70002743;
          if( enemy->getBNpcBaseId() == 3341 && enemy->getMaxHp() == 5556 )
            snowball = true;
        }
        launched |= northerlies && northerlies->isInterrupted();
        if( auto cast = boss->getCurrentAction(); cast && cast->getId() == 3103 )
          covered |= fight->behindIcicle( owner->getPos() );
      }
      if( content == 25 )
      {
        for( const auto& enemy : mobs )
          if( auto cast = enemy->getCurrentAction() )
            keepCasts.emplace( cast->getId(), elapsed );
        shield |= boss->hasStatusEffect( 529 );
        twinJoined |= !!fight->getBNpc( 9250004 ) && boss->isAlive();
      }
      if( content == 24 )
      {
        for( const auto& enemy : mobs )
          if( auto cast = enemy->getCurrentAction() )
            cryptCasts.emplace( cast->getId(), elapsed );
        pursued |= !!fight->getBNpc( 4752747 );
        arrowClear |= pursued && elapsed < 35000 && !fight->getBNpc( 4752747 );
        intercepted |= fight->tamTaraDestination( owner->getId() ).has_value() && pull.layout == 4752990;
        if( auto edda = fight->getBNpc( 4753365 ) )
          veil |= edda->hasFlag( Entity::Untargetable ) && edda->getInvincibilityType() == Common::InvincibilityIgnoreDamage;
        groom |= target->getBNpcBaseId() == 3056;
      }
      if( content == 23 )
      {
        for( const auto& enemy : mobs )
          if( auto cast = enemy->getCurrentAction() )
            islandCasts.emplace( cast->getId(), elapsed );
        hunger |= owner->hasStatusEffect( 202 );
        fed |= boss->hasStatusEffect( 443 );
        breachSeen |= boss->hasFlag( Entity::Untargetable );
        sheltered |= owner->hasStatusEffect( 486 ) && boss->hasFlag( Entity::Untargetable );
        crossing |= owner->hasStatusEffect( 375 );
        storm |= fight->waterspoutHazard().has_value();
      }
      if( content == 22 )
      {
        for( const auto& enemy : mobs )
          if( auto cast = enemy->getCurrentAction() )
            cityCasts.emplace( cast->getId(), elapsed );
        std::set< Entity::GameObjectPtr > party{ owner };
        OfflineParty::addActionTargets( *owner, party, false, false );
        bool trapped = false;
        for( const auto& actor : party )
          if( auto player = actor->getAsPlayer() )
          {
            if( fight->isCaptive( *player ) )
            {
              auto maw = fight->getBNpc( 70002201 );
              if( !maw || !player->hasStatusEffect( 421 ) || !fight->isPriorityTarget( *maw ) )
                return false;
              trapped = true;
            }
            if( auto arioch = fight->getBNpc( 4578116 ); arioch && player->hasStatusEffect( 429 ) )
              flakes |= arioch->hateListGetHighest() == player;
          }
        freed |= devoured && !trapped && killed.count( 70002201 );
        devoured |= trapped;
        if( pull.layout == 4579347 && !wrongPair && elapsed >= 5000 )
        {
          // A mismatch must return both gates, including the first one, for reuse.
          auto north = area.getEObjByName( "Diabolicalgate_0" );
          auto northeast = area.getEObjByName( "Diabolicalgate_1" );
          if( !north || !northeast || north->getPermissionInvisibility() || northeast->getPermissionInvisibility() )
            return false;
          owner->setPos( north->getPos(), false );
          dungeon.interact( *owner, *north );
          if( !north->getPermissionInvisibility() )
            return false;
          owner->setPos( northeast->getPos(), false );
          dungeon.interact( *owner, *northeast );
          owner->setPos( here, false );
          if( north->getPermissionInvisibility() || northeast->getPermissionInvisibility() || owner->hasStatusEffect( 468 ) )
            return false;
          wrongPair = true;
        }
        if( line && line->getId() == 1893 )
        {
          std::vector< Entity::CharaPtr > affected;
          line->snapshotAffectedActors( affected );
          if( line->getCastTimeRest() > 14000 && !owner->hasStatusEffect( 468 ) )
            exposed |= std::find( affected.begin(), affected.end(), owner ) != affected.end() &&
                       std::find( affected.begin(), affected.end(), tank ) != affected.end();
          if( line->getCastTimeRest() < 500 && owner->hasStatusEffect( 468 ) )
            transit |= tank->hasStatusEffect( 468 ) && affected.empty();
        }
      }
      if( content == 21 )
      {
        for( const auto& enemy : mobs )
          if( auto cast = enemy->getCurrentAction() )
            halataliCasts.emplace( cast->getId(), elapsed );
        manawall |= owner->hasStatusEffect( 169 );
        gloam |= owner->hasStatusEffect( 476 );
        if( pull.layout == 4620363 )
        {
          unsigned bound = owner->hasStatusEffect( 434 ) ? 1u : 0u;
          for( const auto& member : rosters.at( 127 ).companions )
            if( member.pActor && member.pActor->hasStatusEffect( 434 ) )
              ++bound;
          if( auto device = fight->getAvailableDevice(); device && device->getName().find( "Thalsscepter" ) == 0 )
          {
            if( !boundAt && bound == 2 )
              boundAt = elapsed;
          }
          else if( boundAt )
          {
            // A rescue must release both players before expiry, while Mumuepo is still alive.
            if( auto mage = fight->getBNpc( 4600224 ); mage && mage->isAlive() )
              rescued |= !bound && elapsed - boundAt < 16000;
            boundAt = 0;
          }
        }
      }
      if( content == 12 && pull.layout == 4090098 && line &&
          ( line->getId() == 1104 || line->getId() == 1442 ) && line != previousVoice )
      {
        // Consecutive voices can share an action ID. Count distinct casts.
        if( elapsed - lastVoice < ( voices ? 20000u : 23000u ) || elapsed - lastVoice > 26000 )
          return false;
        previousVoice = line;
        lastVoice = elapsed;
        ++voices;
      }
      if( content == 20 )
      {
        if( line && line->getId() == 2182 && !firstToss )
          firstToss = elapsed;
        if( line && line->getId() == 1940 && !firstCannon )
          firstCannon = elapsed;
        surge |= line && line->getId() == 2177;
        unsigned active = 0;
        for( const auto& emitter : boss->getSubActors() )
          if( emitter.pAction && emitter.pAction->getId() == 1923 )
            ++active;
        crosses = std::max( crosses, active );
        if( pull.layout == 4599073 )
        {
          if( !immune && boss->hasStatusEffect( 481 ) )
            ++carpets;
          immune = boss->hasStatusEffect( 481 );
          for( const auto& mob : mobs )
            if( mob->getLayoutId() == 4621582 )
            {
              if( mob->getMaxHp() != 5556 )
                return false;
              bombs.insert( mob->getId() );
              if( auto cast = mob->getCurrentAction(); cast && cast->getId() == 1935 )
                detonating.insert( mob->getId() );
            }
        }
      }
      if( content == 19 )
      {
        if( line )
        {
          manorHardOpener.emplace( line->getId(), elapsed );
          if( line != previousRain && line->getId() >= 1720 && line->getId() <= 1722 )
          {
            ++rains;
            previousRain = line;
          }
        }
        if( pull.layout == 4505862 )
        {
          unsigned active = 0, cutting = 0;
          for( const auto& emitter : boss->getSubActors() )
          {
            if( emitter.pAction && emitter.pAction->getId() == 1706 )
              ++active;
            if( emitter.pAction && emitter.pAction->getId() == 1708 )
              ++cutting;
          }
          lanceCount = std::max( lanceCount, active );
          blades = std::max( blades, cutting );
        }
      }
      if( content == 18 )
      {
        // A 30,000 HP drop in a single simulation step distinguishes Burst from normal party damage.
        if( pull.layout == 4498668 && previousHp >= boss->getHp() + 30000 )
          ++waymakerHits;
        previousHp = boss->getHp();
        if( !copperStart && boss->getState() == Entity::BNpcState::Combat && boss->hateListGetHighest() )
          copperStart = elapsed + 1;
        if( line && copperStart )
          copperOpener.emplace( line->getId(), elapsed + 1 - copperStart );
        for( const auto& [ layout, add ] : adds )
        {
          if( layout == 4507199 && ( boss->isAlive() || add->getMaxHp() != 6194 ) )
            return false;
          if( layout == 4498690 && add->getMaxHp() != 2778 )
            return false;
          if( layout == 4577644 && add->getMaxHp() != 3139 )
            return false;
        }
      }
      if( content == 17 )
      {
        // Start the clock at engagement. A passive boss can wait for the first player hit.
        if( !pharosStart && boss->getState() == Entity::BNpcState::Combat && boss->hateListGetHighest() )
          pharosStart = elapsed + 1;
        for( const auto& member : mobs )
        {
          if( fight->getBNpc( member->getLayoutId() ) != member )
            continue;
          if( auto cast = member->getCurrentAction() )
            pharosOpener.emplace( cast->getId(), elapsed + 1 - pharosStart );
          switch( member->getBNpcBaseId() )
          {
            case 2300: if( member->getMaxHp() != 1916 ) return false; break;
            case 2295:
            case 2296: if( member->getMaxHp() != 138 ) return false; break;
            case 2293:
              if( member->getMaxHp() != 3500 || member->getChannelingTarget() == Common::INVALID_GAME_OBJECT_ID )
                return false;
              hatchling = true;
              break;
            case 2294:
              if( member->getMaxHp() != 2778 )
                return false;
              hatchling = true;
              break;
            case 2330: if( member->getMaxHp() != 2222 ) return false; break;
            case 2288: if( member->getMaxHp() != 1722 ) return false; break;
            case 2289: if( member->getMaxHp() != 1444 ) return false; break;
          }
        }
        if( auto rage = boss->getStatusEffectById( 372 ) )
        {
          if( rage->getParam() > 16 )
            return false;
          broodRage |= rage->getParam() == 8;
        }
        if( line && line->getId() == 1494 && line != previousStorm )
        {
          if( !boss->hasStatusEffect( 412 ) )
            return false;
          stormStarts.push_back( elapsed );
          previousStorm = line;
        }
        if( pull.layout == 4378135 )
        {
          sirenUntargetable |= boss->hasFlag( Entity::Untargetable );
          if( line && line->getId() == 1487 && !sirenCadenza )
          {
            if( !sirenUntargetable || Common::Util::distance( boss->getPos(), fight->getPos() ) > 0.6f )
              return false;
            sirenCadenza = true;
          }
          if( line && line->getId() == 1484 && !sirenLunge )
          {
            const float offset = Common::Util::distance( boss->getPos(), fight->getPos() );
            if( offset < 11.f || offset > 18.f )
              return false;
            sirenLunge = true;
          }
        }
      }
      if( content == 14 )
      {
        for( const auto& member : mobs )
        {
          if( fight->getBNpc( member->getLayoutId() ) != member )
            continue;
          if( member->getLayoutId() == 4270132 && boss->getHpPercent() > 33 )
            return false;
          if( auto cast = member->getCurrentAction() )
          {
            keepOpener.emplace( cast->getId(), elapsed );
            if( cast->getId() == 1045 || cast->getId() == 1046 )
            {
              if( std::cos( cast->getRot() ) < 0.99f || ( cast->getId() == 1045 ) != ( member->getLayoutId() == 4265066 ) )
                return false;
              laneStarts.emplace( member->getLayoutId(), elapsed );
            }
            if( cast->getId() == 1073 && std::cos( cast->getRot() - boss->getRot() ) < -0.99f )
              rearCone = true;
          }
        }
        if( pull.layout == 3995506 && boss->getPos().z > -150.f )
          wallAdvanced = true;
      }
      if( content == 10 )
      {
        for( const auto& member : mobs )
        {
          if( fight->getBNpc( member->getLayoutId() ) != member )
            continue;
          if( member != boss && member->getMaxHp() != ( pull.layout == 4084019 ? 1833u : 611u ) )
            return false;
          if( auto cast = member->getCurrentAction() )
          {
            palaceOpener.emplace( cast->getId(), elapsed );
            if( cast->getId() == 949 && member->getHp() != 1 )
              return false;
            if( cast->getId() == 1394 )
            {
              if( !firstFire )
                firstFire = elapsed;
              repeatedFire |= elapsed >= firstFire + 10900 && elapsed <= firstFire + 11700;
            }
          }
        }
        if( pull.layout == 4084028 )
        {
          sharpened |= elapsed >= 18800 && elapsed <= 22000 && boss->hasStatusEffect( 211 );
          knifeSpent |= sharpened && elapsed >= 25900 && elapsed <= 27500 && !boss->hasStatusEffect( 211 );
          grudgeCharged |= line && line->getId() == 947 && boss->hasStatusEffect( 351 );
          rancorSpent |= grudgeCharged && !line && !boss->hasStatusEffect( 351 );
        }
      }
      if( content == 15 || content == 16 )
      {
        magitekField |= boss->hasStatusEffect( 350 );
        for( const auto& member : mobs )
          if( auto cast = member->getCurrentAction(); cast && fight->getBNpc( member->getLayoutId() ) == member )
            imperialOpener.emplace( cast->getId(), elapsed );
      }
      if( content == 5 && line )
      {
        valeOpener.emplace( line->getId(), elapsed );
        if( line->getId() == 1033 && line != lastDust )
        {
          dustPair |= lastDust && boss->getHpPercent() < 60 && elapsed - dustStart >= 5500 && elapsed - dustStart <= 8500;
          lastDust = line;
          dustStart = elapsed;
        }
      }
      if( content == 13 )
      {
        damageUp |= boss->hasStatusEffect( 290 );
        if( line )
        {
          const auto id = line->getId();
          cursedGaze |= id == 512 && elapsed >= 6000 && elapsed <= 9000;
          dreadGaze |= id == 513 && elapsed >= 18400 && elapsed <= 22000;
          doubleSmash |= id == 1125;
          elbowDrop |= id == 1124;
          if( id == 958 && line != previousDesolation )
          {
            const bool tethered = boss->getInvincibilityType() == Common::InvincibilityIgnoreDamage;
            shieldRepeat |= tethered && lastDesolation && elapsed - lastDesolation >= 5300 && elapsed - lastDesolation <= 5500;
            finalDesolation |= !tethered && pitch;
            lastDesolation = elapsed;
            previousDesolation = line;
          }
        }
      }
      const bool vigilHidden = content == 11 && pull.layout == 4001014 &&
                               ( boss->hasFlag( Entity::Untargetable ) || boss->hasFlag( Entity::Invisible ) );
      if( pull.layout == 4002814 )
      {
        if( line )
        {
          if( !clap && ( line->getId() != 1417 || elapsed < 7500 || elapsed > 8500 ) )
            return false;
          clap = true;
          grit |= line->getId() == 1418;
          rockslide |= line->getId() == 1419;
        }
        // A three-second Stone Skull must not permanently stop companion updates.
        for( const auto& member : rosters.at( 127 ).companions )
          if( auto actor = member.pActor )
          {
            if( !actor->hasStatusEffect( 2 ) )
              stunnedSince.erase( actor->getId() );
            else if( elapsed - stunnedSince.emplace( actor->getId(), elapsed ).first->second > 3500 )
              return false;
          }
      }
      if( pull.layout == 3977791 && line )
      {
        if( !dragonBreath && line->getId() == 559 )
        {
          if( elapsed < 6000 || elapsed > 8500 )
            return false;
          dragonBreath = true;
        }
        if( !toxicVomit && line->getId() == 563 )
        {
          if( boss->getHpPercent() > 65 )
            return false;
          toxicVomit = true;
        }
      }
      if( content == 20007 )
      {
        const auto* warning = dungeon.missileWarning();
        const auto helper = fight->getBNpc( 4267205 );
        const auto strike = helper ? helper->getCurrentAction() : nullptr;
        westwindFire |= !dungeon.firebombs().empty();
        westwindWarning |= warning != nullptr;
        westwindImpact |= strike && strike->getId() == 1144;
        // The helper remains after the missile hits. Only flee during the
        // warning and the actual cast, then return to melee around the fires.
        const auto impact = strike ? helper->getPos() : Common::Vector3{};
        const auto* center = warning ? warning : strike ? &impact : nullptr;
        auto destination = boss->getPos();
        if( center )
        {
          const auto away = here - *center;
          const auto length = Common::Util::distance( here, *center );
          destination = *center + ( length > 0.1f ? away * ( 17.f / length ) : Common::Vector3{ 17.f, 0, 0 } );
        }
        bool leaveFire = false;
        for( const auto& fire : dungeon.firebombs() )
        {
          const auto away = here - fire.actor->getPos();
          const auto length = Common::Util::distance( here, fire.actor->getPos() );
          if( !center && length < 4.5f )
          {
            destination = here + ( length > 0.1f ? away : Common::Vector3{ 1.f, 0, 0 } );
            leaveFire = true;
            break;
          }
        }
        const auto length = Common::Util::distance( here, destination );
        if( length > 0.6f && ( center || leaveFire || distance > reach ) )
          owner->setPos( here + ( destination - here ) * ( 0.6f / length ), false );
      }
      else if( content == 20002 && !captive && line && line->getId() == 650 )
      {
        if( line->coversPosition( here ) )
        {
          const Common::Vector3 side{ std::cos( line->getRot() ), 0.f, -std::sin( line->getRot() ) };
          const auto offset = here - boss->getPos();
          const float sign = offset.x * side.x + offset.z * side.z < 0.f ? -1.f : 1.f;
          const auto step = here + side * ( sign * 0.6f );
          owner->setPos( fight->outsidePlatform( step ) ? here - side * ( sign * 0.6f ) : step, false );
        }
      }
      else if( content == 20003 && line && line->getId() == 667 )
      {
        // Simulate the leader taking cover instead of following Garuda through the Song.
        if( line->coversPosition( here ) )
        {
          Common::Vector3 step{};
          float nearest = 50.f;
          for( uint32_t layout = 4246138; layout <= 4246141; ++layout )
          {
            auto pillar = fight->getBNpc( layout );
            if( !pillar || !pillar->isAlive() )
              continue;
            const auto away = pillar->getPos() - boss->getPos();
            const auto cover = pillar->getPos() + away * ( 3.f / Common::Util::distance( pillar->getPos(), boss->getPos() ) );
            const auto length = Common::Util::distance( here, cover );
            if( length < nearest && !line->coversPosition( cover ) )
            {
              nearest = length;
              step = ( cover - here ) * ( 0.6f / std::max( 0.6f, length ) );
            }
          }
          if( nearest < 50.f )
            owner->setPos( here + step, false );
        }
      }
      else if( content == 9 && dungeon.partyDestination() )
      {
        const auto delta = *dungeon.partyDestination() - here;
        const auto length = Common::Util::distance( *dungeon.partyDestination(), here );
        if( length > 0.6f )
          owner->setPos( here + delta * ( 0.6f / length ), false );
      }
      else if( content == 12 && pull.layout == 4090078 && dungeon.earthbreak() )
      {
        const auto hazard = *dungeon.earthbreak();
        const auto delta = here - hazard;
        const float horizontal = std::hypot( delta.x, delta.z );
        if( horizontal < 15.5f )
        {
          // Run at six yalms per second on the arena floor. Normalizing a
          // 3D offset directly under the marker could launch the player.
          auto away = horizontal > 0.01f ? Common::Vector3{ delta.x / horizontal, 0.f, delta.z / horizontal } :
                                          Common::Vector3{ 1.f, 0.f, 0.f };
          if( !fight->isPositionInside( hazard + away * 16.f ) )
          {
            // At the rim run tangentially to the arena instead.
            const auto radial = hazard - fight->getPos();
            away = Common::Vector3{ -radial.z, 0.f, radial.x }.normalize();
            if( away.x * delta.x + away.z * delta.z < 0.f )
              away = away * -1.f;
          }
          const auto step = here + away * 0.6f;
          const auto nav = area.getNaviProvider();
          if( !nav || !nav->hasNaviMesh() )
            return false;
          const auto floor = nav->findNearestPosition( step.x, step.y, step.z );
          if( !fight->isPositionInside( floor ) || Common::Util::distance( floor, step ) > 1.f )
            return false;
          owner->setPos( floor, false );
        }
      }
      else if( content == 12 && pull.layout == 4090098 && line &&
               ( line->getId() == 1104 || line->getId() == 1442 ) )
      {
        if( line->coversPosition( here ) )
        {
          Common::Vector3 best = here;
          float nearest = 1000.f;
          for( float radius : { 1.5f, 3.5f, 6.f, 8.f, 10.f, 14.f, 20.f } )
            for( int i = 0; i < 24; ++i )
            {
              const float angle = i * 2.f * PI / 24.f;
              const Common::Vector3 point{ boss->getPos().x + std::cos( angle ) * radius, boss->getPos().y,
                                           boss->getPos().z + std::sin( angle ) * radius };
              const float length = Common::Util::distance( here, point );
              if( length < nearest && !line->coversPosition( point ) )
              {
                nearest = length;
                best = point;
              }
            }
          if( nearest < 1000.f )
          {
            const auto delta = best - here;
            const float length = Common::Util::distance( best, here );
            owner->setPos( here + delta * ( std::min( 0.6f, length ) / std::max( 0.01f, length ) ), false );
          }
        }
      }
      else if( auto fruit = dungeon.cleansingFruit( *owner ); content == 5 && fruit )
      {
        const auto length = Common::Util::distance( fruit->getPos(), here );
        if( length > 3.f )
          owner->setPos( here + ( fruit->getPos() - here ) * ( 0.6f / length ), false );
        else
        {
          dungeon.interact( *owner, *fruit );
          cleansed = true;
          if( !fruit->getPermissionInvisibility() || owner->hasStatusEffect( pull.layout == 4021158 ? 302 : 303 ) )
            return false;
        }
      }
      else if( content == 13 && pull.layout == 70001301 && dungeon.partyDestination() )
      {
        const auto delta = *dungeon.partyDestination() - here;
        const auto length = Common::Util::distance( *dungeon.partyDestination(), here );
        if( length > 0.6f )
          owner->setPos( here + delta * ( 0.6f / length ), false );
      }
      else if( ( content == 21 || content == 22 || content == 23 ) && captive )
      {
        // Wait for the rescue instead of moving a bound player.
      }
      else if( content == 27 )
      {
        auto goal = fight->snowcloakGoal( owner->getId() );
        auto destination = goal.value_or( target->getPos() );
        auto length = Common::Util::distance( here, destination );
        if( length > ( goal ? 0.6f : reach ) && !owner->hasStatusEffectByFlag( Common::StatusEffectFlag::LockMovement ) )
          owner->setPos( here + ( destination - here ) * ( 0.6f / length ), false );
      }
      else if( content == 25 )
      {
        auto gun = fight->getBNpc( 9250030 );
        auto destination = gun && elapsed > 3000 ? gun->getPos() : target->getPos();
        auto length = Common::Util::distance( here, destination );
        if( length > ( gun ? 1.f : reach ) )
          owner->setPos( here + ( destination - here ) * ( 0.6f / length ), false );
        if( gun && elapsed > 3000 && !boss->hasStatusEffect( 529 ) )
          shot |= fight->fireBertha( 0, *owner );
      }
      else if( content == 24 )
      {
        auto intercept = fight->tamTaraDestination( owner->getId() );
        auto destination = intercept.value_or( target->getPos() );
        auto length = Common::Util::distance( here, destination );
        if( !owner->hasStatusEffectByFlag( Common::StatusEffectFlag::LockMovement ) &&
            length > ( intercept ? 0.6f : reach ) )
          owner->setPos( here + ( destination - here ) * ( 0.6f / length ), false );
      }
      else if( content == 23 )
      {
        auto destination = target->getPos();
        auto tree = fight->getAvailableDevice();
        auto shelter = fight->hullbreakerShelter( 0 );
        auto jet = fight->krakenCrossing( here, destination );
        if( auto hazard = fight->waterspoutHazard() )
        {
          // Leave the marked island and wait out the blast before returning.
          if( Common::Util::distance( here, *hazard ) > 23.f )
          {
            jet.reset();
            destination = here;
          }
          else
          {
            const Common::Vector3 east{ -326, 2, 38 }, west{ -377, 2, 25 };
            jet = fight->krakenCrossing( here, here.x > -352.f ? west : east );
          }
        }
        if( tree )
          destination = tree->getPos();
        else if( shelter )
          destination = *shelter;
        else if( jet )
          destination = *jet;
        const auto length = Common::Util::distance( destination, here );
        if( tree && length <= 3.f )
          dungeon.interact( *owner, *tree );
        else if( length > 0.6f && ( tree || shelter || jet || ( !target->hasFlag( Entity::Untargetable ) && length > reach ) ) )
          owner->setPos( here + ( destination - here ) * ( 0.6f / length ), false );
      }
      else if( content == 22 && fight->getAvailableDevice() )
      {
        auto gate = fight->getAvailableDevice();
        const auto length = Common::Util::distance( here, gate->getPos() );
        if( length > 3.f )
          owner->setPos( here + ( gate->getPos() - here ) * ( 0.6f / length ), false );
        else
          dungeon.interact( *owner, *gate );
      }
      else if( content == 21 && ( fight->getAvailableDevice() ||
               ( line && ( line->getId() == 2075 || ( line->getId() == 2099 && !owner->hasStatusEffect( 476 ) ) ) ) ) )
      {
        auto device = fight->getAvailableDevice();
        if( !device && line->getId() == 2099 )
          device = area.getEObjByName( "Shadowyorb" );
        auto dest = device ? device->getPos() : fight->getBNpc( 4620352 )->getPos();
        auto length = Common::Util::distance( here, dest );
        if( length > 2.5f )
          owner->setPos( here + ( dest - here ) * ( 0.6f / length ), false );
        else if( device )
          dungeon.interact( *owner, *device );
      }
      else if( content == 11 || content == 21 || content == 22 || content == 26 )
      {
        auto unsafe = [&]( const Common::Vector3& point ) {
          if( content == 26 )
          {
            if( auto sand = fight->getBNpc( 70002608 ); sand && Common::Util::distance( point, sand->getPos() ) < 8.6f )
              return true;
            for( const auto& enemy : mobs )
              if( auto attack = enemy->getCurrentAction(); attack && attack->getId() != 3105 &&
                  attack->isAreaAttack() && attack->coversPosition( point ) )
                return true;
            return false;
          }
          if( content == 21 || content == 22 )
          {
            for( const auto& enemy : mobs )
            {
              auto cast = enemy->getCurrentAction();
              if( cast && cast->isAreaAttack() && cast->coversPosition( point ) )
                return true;
              for( const auto& helper : enemy->getSubActors() )
                if( helper.pAction && helper.pAction->coversPosition( point ) )
                  return true;
            }
            return false;
          }
          if( pull.layout == 4001014 )
          {
            for( const auto& pool : dungeon.icePools() )
              if( Common::Util::distance( point, pool.actor->getPos() ) < 6.f )
                return true;
            if( auto helper = fight->getBNpc( 4270034 ) )
              for( const auto& sub : helper->getSubActors() )
                if( sub.pAction && sub.pAction->coversPosition( point ) )
                  return true;
          }
          return line && ( line->getId() == 903 || line->getId() == 1023 || line->getId() == 1026 ) &&
                 line->coversPosition( point );
        };
        auto stepTo = [&]( const Common::Vector3& destination ) {
          const float length = Common::Util::distance( here, destination );
          if( length > 0.01f )
            owner->setPos( here + ( destination - here ) * ( std::min( 0.6f, length ) / length ), false );
        };
        auto nearestSafe = [&]( const Common::Vector3& goal ) {
          const auto center = fight->getPos();
          const float arena = fight->getSafeRadius();
          Common::Vector3 best = here;
          float bestScore = std::numeric_limits< float >::max();
          for( float radius : { 1.f, 2.f, 3.f, 5.f, 8.f, 12.f, 16.f, 22.f, 28.f } )
            for( int i = 0; i < 24; ++i )
            {
              const float angle = i * 2.f * PI / 24.f;
              const Common::Vector3 point{ here.x + std::cos( angle ) * radius, here.y,
                                           here.z + std::sin( angle ) * radius };
              if( Common::Util::distance( point, center ) > arena || unsafe( point ) )
                continue;
              const float score = Common::Util::distance( point, goal );
              if( score < bestScore )
              {
                bestScore = score;
                best = point;
              }
            }
          return best;
        };
        // Move radially out of Needles and hold just beyond its edge.
        // Recomputing a path toward the caster each frame can oscillate
        // through the centre when the player starts on the telegraph.
        Action::ActionPtr needles;
        if( content == 26 )
          for( const auto& enemy : mobs )
            if( auto hit = enemy->getCurrentAction(); hit && ( hit->getId() == 3104 || hit->getId() == 3106 ) &&
                Common::Util::distance( hit->getPos(), here ) < 11.f )
              needles = hit;
        if( needles )
        {
          const auto origin = needles->getPos();
          const auto delta = here - origin;
          const float length = Common::Util::distance( origin, here );
          stepTo( length > 0.1f ? origin + delta * ( 12.f / length ) : here + Common::Vector3{ 1, 0, 0 } );
        }
        else if( vigilHidden )
        {
          if( unsafe( here ) )
            stepTo( nearestSafe( here ) );
          else if( Common::Util::distance( here, fight->getPos() ) > fight->getSafeRadius() )
            stepTo( nearestSafe( fight->getPos() ) );
        }
        else if( distance > reach )
        {
          if( !unsafe( here ) && !unsafe( here + ( target->getPos() - here ) * ( 0.6f / distance ) ) )
            owner->setPos( here + ( target->getPos() - here ) * ( 0.6f / distance ), false );
          else
            stepTo( nearestSafe( target->getPos() ) );
        }
        else if( unsafe( here ) )
          stepTo( nearestSafe( target->getPos() ) );
      }
      else if( !captive && distance > reach && ( pull.layout != 3977791 || elapsed >= 2000 ) )
        owner->setPos( here + ( target->getPos() - here ) * ( 0.6f / distance ), false );
      owner->Chara::update( now );
      players.onUpdate( *owner, now );
      if( !captive && !vigilHidden && elapsed % 2500 == 2000 && distance <= reach && ( content == 21 || content == 22 || content == 23 || content == 24 || content == 25 || content == 27 || content == 26 || content == 28 ? target : boss )->isAlive() && owner->isAlive() )
      {
        owner->face( target->getPos() );
        actions.handleTargetedAction( *owner, 75, target->getId(), 0 );
      }
      // Trash pulls have no primary boss. The tank may pick any linked enemy.
      if( ( ( content == 26 && pull.layout >= 70002630 ) || ( content == 28 && pull.layout >= 70002850 ) ) && elapsed >= 8000 )
        for( const auto& [ layout, enemy ] : adds )
          tanked |= enemy->hateListGetHighest() == tank;
      if( content == 23 && pull.layout == 4724958 )
        tanked |= target->hateListGetHighest() == tank;
      if( content == 22 && pull.layout == 4619009 )
        tanked |= flakes; // Arioch follows Scale Flakes instead of the ordinary tank.
      tanked |= elapsed >= 8000 && ( boss->hateListGetHighest() == tank ||
                ( ( content == 20007 || content == 15 || content == 16 ) && boss->hateListGetHighest() &&
                  boss->hateListGetHighest() == find( FIRST_COMPANION_ID + 3 ) ) );
      poison |= tank->hasStatusEffect( 18 ) || owner->hasStatusEffect( 18 );
      sealed |= fight->isLocked();
      if( auto pod = area.getActiveBNpcByLayoutId( 3656521 ) )
      {
        if( pod->getMaxHp() != 595 )
          return false;
        web = true;
      }
      for( const auto& [ layout, enemy ] : adds )
        if( !enemy->isAlive() )
          killed.insert( enemy->getLayoutId() );
      if( !owner->isAlive() || fight->getBNpc( boss->getLayoutId() ) != boss )
        break;
    }
    const bool clear = fight->getStatus() == Encounter::EncounterStatus::SUCCESS;
    if( content == 17 && pull.layout == 4378135 && clear && ( !sirenCadenza || !sirenLunge ) )
    {
      Logger::error( "Siren regression failed: clear={} cadenza={} lunge={} untargetable={}", clear, sirenCadenza,
                     sirenLunge, sirenUntargetable );
      return false;
    }
    if( !clear )
    {
      Logger::error( "Boss position {} {} {}, player {} {} {}", boss->getPos().x, boss->getPos().y, boss->getPos().z,
                     owner->getPos().x, owner->getPos().y, owner->getPos().z );
      for( auto& [ id, mob ] : adds )
        Logger::error( "Add {} HP {}", id, mob->getHp() );
      if( auto lamp = dungeon.nearestLamp( owner->getPos() ) )
        Logger::error( "Still lit {}", lamp->getName() );
      for( const auto& member : rosters.at( 127 ).companions )
        if( auto actor = member.pActor )
          Logger::error( "{} alive={} visible={} range={} target={} combat={} bound={} owner={} boss={}", actor->getName(),
                         actor->isAlive(), member.visible, Common::Util::distance( boss->getPos(), actor->getPos() ),
                         actor->getTargetId(), actor->isInCombat(), actor->getBoundEncounterId(),
                         owner->getBoundEncounterId(), boss->getBoundEncounterId() );
    }
    Logger::info( "{} party {} {}ms clear={} tanked={} sealed={} poison={} web={} adds={}/{} boss HP={} owner={} tank={}",
                  ( content == 20007 || content == 15 || content == 16 ) ? "Full" : "Light", pull.key, elapsed, clear,
                  tanked, sealed, poison, web, killed.size(), adds.size(), boss->getHp(), owner->getHp(), tank->getHp() );
    const bool lockout = pull.layout != 3633689 && content != 10 && content != 14 && content != 17 && content != 18 && content != 19 && content != 20 && content != 21 && content != 22 && content != 23 && content != 24 && content != 25 && content != 27 && content != 26 && content != 28 && content != 20002 && content != 20003 && content != 20007 &&
                         content != 15 && content != 16 &&
                         ( content != 9 || pull.layout == 4002742 || pull.layout == 4002814 || pull.layout == 4003478 );
    if( !clear || ( ( lockout || content != 9 ) && elapsed > 9000 && !tanked &&
        pull.layout != 9250002 && pull.layout != 9250001 ) ||
        ( lockout && elapsed > 18000 && !sealed ) )
      return false;
    owner->setAutoattack( false );
    owner->setTargetId( Common::INVALID_GAME_OBJECT_ID64 );
    // Allow normal healing and Raise during the walk between boss rooms.
    // Skipping the corridors should not also skip all recovery ticks.
    if( &pull != &pulls.back() )
    {
      for( int i = 0; i < 200; ++i )
      {
        clock.advance( 100 );
        auto now = Common::Util::getTimeMs();
        tasks.update( now );
        owner->Chara::update( now );
        players.onUpdate( *owner, now );
      }
    }
    if( content == 20002 )
    {
      if( !heartGaol || !laterGaol || !sepulchre || !weight || !killed.count( 4249552 ) || owner->hasStatusEffect( 292 ) ||
          owner->hasCondition( Common::PlayerCondition::StatusAffliction20 ) ||
          area.getDirectorVar( 0 ) != 0x27 || area.getDirectorVar( 1 ) )
      {
        Logger::error( "Titan heart gaol={} later gaol={} Sepulchre={} Weight={} gaol killed={} floor={} transition={}",
                       heartGaol, laterGaol, sepulchre, weight, killed.count( 4249552 ),
                       area.getDirectorVar( 0 ), area.getDirectorVar( 1 ) );
        return false;
      }
    }
    else if( content == 15 || content == 16 )
    {
      constexpr uint8_t castrumProgress[] = { 1, 1, 1, 2, 3, 4, 255 };
      const auto sequence = content == 15 ? castrumProgress[ &pull - pulls.data() ] :
                            &pull == &pulls.back() ? 255 : &pull - pulls.data() + 2;
      const auto opened = [ & ]( uint32_t action, unsigned earliest, unsigned latest ) {
        const auto start = imperialOpener.find( action );
        return start != imperialOpener.end() && start->second >= earliest && start->second <= latest;
      };
      // The stationary Bits must be reachable by the party on both waves.
      // An out-of-bounds Bit used to stall the fight at the second spawn.
      if( pull.layout == 4305719 )
        for( auto layout : { 4311184, 70001601, 70001602, 70001603, 70001604, 70001605 } )
          if( !killed.count( layout ) || adds.at( layout )->getMaxHp() != 1111 )
            return false;
      if( area.getDirectorVar( 0 ) != sequence ||
          ( pull.layout == 4248226 && !opened( 1432, 11800, 16000 ) ) ||
          ( pull.layout == 4248840 && !opened( 1433, 22000, 28000 ) ) ||
          ( pull.layout == 4249473 && ( !magitekField || !imperialOpener.count( 1427 ) ) ) ||
          ( pull.layout == 4249676 && ( elapsed < 90000 || elapsed > 130000 ) ) ||
          ( pull.layout == 4302710 && !imperialOpener.count( 1149 ) ) ||
          ( pull.layout == 4304853 && !opened( 1370, 9000, 15000 ) ) ||
          ( pull.layout == 4305650 && !imperialOpener.count( 1197 ) ) ||
          ( pull.layout == 4305689 && !opened( 1421, 6000, 12000 ) ) ||
          ( pull.layout == 4305719 && ( !opened( 1421, 14600, 21000 ) || !imperialOpener.count( 1191 ) ||
                                        !opened( 1190, 84200, 88000 ) || !imperialOpener.count( 1193 ) ) ) ||
          ( pull.layout == 4305720 && !imperialOpener.count( 1377 ) ) )
        return false;
    }
    else if( content == 10 )
    {
      const auto opened = [ & ]( uint32_t id, unsigned expected ) {
        const auto it = palaceOpener.find( id );
        return it != palaceOpener.end() && it->second >= expected - 400 && it->second <= expected + 500;
      };
      if( pull.layout == 4084017 && ( !opened( 950, 11400 ) || !opened( 942, 14500 ) || !opened( 941, 31100 ) || !poison ) )
        return false;
      if( pull.layout == 4084019 && ( !opened( 1394, 8800 ) || !repeatedFire || killed.size() != 3 ) )
        return false;
      if( pull.layout == 4084028 && ( !opened( 947, 29900 ) || !palaceOpener.count( 949 ) || killed.size() != 6 ||
          !sharpened || !knifeSpent || !grudgeCharged || !rancorSpent ) )
      {
        Logger::error( "Tonberry King sharpened={} knife spent={} charged={} Rancor spent={}",
                       sharpened, knifeSpent, grudgeCharged, rancorSpent );
        return false;
      }
      const auto sequence = &pull == &pulls.back() ? 255 : &pull - pulls.data() + 1;
      const auto checkpoint = dungeon.getCheckpoint();
      if( area.getDirectorVar( 0 ) != sequence ||
          ( pull.layout == 4084017 && ( !checkpoint || Common::Util::distance( *checkpoint, { 43.f, 0.f, -231.f } ) > 0.1f ) ) ||
          ( pull.layout == 4084019 && ( !checkpoint || Common::Util::distance( *checkpoint, { 73.f, 6.f, -436.f } ) > 0.1f ) ) )
        return false;
    }
    else if( content == 14 )
    {
      auto opened = [ & ]( uint32_t id, unsigned expected ) {
        auto it = keepOpener.find( id );
        return it != keepOpener.end() && it->second >= expected - 500 && it->second <= expected + 600;
      };
      if( pull.layout == 3995259 && ( !keepOpener.count( 1082 ) || !keepOpener.count( 1085 ) ||
          !keepOpener.count( 1078 ) || !keepOpener.count( 1079 ) || !keepOpener.count( 1087 ) ||
          !adds.count( 4270134 ) || adds.at( 4270134 )->getMaxHp() != 1389000 ||
          !adds.count( 4270132 ) || adds.at( 4270132 )->getMaxHp() != 5167 || !killed.count( 4270171 ) ) )
        return false;
      if( pull.layout == 3995506 && ( !opened( 1045, 6400 ) || !opened( 1046, 10400 ) || !opened( 1047, 31300 ) ||
          laneStarts.size() != 3 || laneStarts[ 4306240 ] != laneStarts[ 4306242 ] || !wallAdvanced ) )
        return false;
      if( pull.layout == 3995394 && ( !opened( 1073, 3200 ) || !rearCone || !keepOpener.count( 584 ) ||
          !opened( 1074, 40200 ) || !adds.count( 4248828 ) || adds.at( 4248828 )->getMaxHp() != 4132 ) )
        return false;
      const auto sequence = &pull == &pulls.back() ? 255 : &pull - pulls.data() + 1;
      const auto checkpoint = dungeon.getCheckpoint();
      if( area.getDirectorVar( 0 ) != sequence ||
          ( pull.layout == 3995259 && ( !checkpoint || Common::Util::distance( *checkpoint, { 200.f, 22.f, -140.f } ) > 0.1f ) ) ||
          ( pull.layout == 3995506 && ( !checkpoint || Common::Util::distance( *checkpoint, { 0.f, 48.f, 11.f } ) > 0.1f ) ) )
        return false;
    }
    else if( content == 26 )
    {
      auto opened = [&]( unsigned id, unsigned ms ) {
        auto it = hardCasts.find( id );
        return it != hardCasts.end() && it->second >= ms && it->second <= ms + 2500;
      };
      if( ( pull.layout == 4893332 && ( corePhases != 7 || !opened( 2898, 4800 ) ||
              !adds.count( 70002604 ) || !adds.count( 70002608 ) ) ) ||
          ( pull.layout == 4893336 && ( needleCasts != 3 || !opened( 3106, 7200 ) ||
              !opened( 3105, 12500 ) || !adds.count( 70002614 ) || adds.at( 70002614 )->isAlive() ) ) ||
          ( pull.layout == 4893337 && ( !hardCasts.count( 3110 ) || !adds.count( 70002620 ) ) ) )
      {
        Logger::error( "Qarn Hard {} phases {} needles {} storm {} circle {} needle {} light {} helpers {}",
          pull.layout, corePhases, needleCasts, hardCasts[2898], hardCasts[3106], hardCasts[3105], hardCasts[3110], adds.size() );
        return false;
      }
    }
    else if( content == 28 )
    {
      auto started = [&]( unsigned id, unsigned ms ) {
        auto it = hardCasts.find( id );
        return it != hardCasts.end() && it->second >= ms && it->second <= ms + 3500;
      };
      if( ( pull.layout == 4887906 && ( !started( 3060, 24000 ) || !adds.count( 70002801 ) ) ) ||
          ( pull.layout == 70002867 && ( !adds.count( 70002890 ) || adds.at( 70002890 )->getMaxHp() != 138 ) ) ||
          ( pull.layout == 70002870 && ( !adds.count( 70002893 ) || adds.at( 70002893 )->getMaxHp() != 138 ) ) ||
          ( pull.layout == 4888017 && ( !adds.count( 70002810 ) || !adds.count( 70002819 ) || adds.at( 70002819 )->isAlive() ) ) ||
          ( pull.layout == 4888166 && ( !started( 3069, 9700 ) || !started( 3070, 3700 ) || !started( 3266, 33700 ) ||
                                         !adds.count( 70002830 ) || !adds.count( 70002842 ) ||
                                         adds.at( 70002830 )->getMaxHp() != 2500 || adds.at( 70002842 )->getMaxHp() != 2916 ) ) )
      {
        Logger::error( "Sastasha Hard {} rotation check failed, Screw {} Jet {} Blot {} helpers {}",
                       pull.layout, hardCasts[3060], hardCasts[3069], hardCasts[3070], adds.size() );
        return false;
      }
    }
    else if( content == 27 )
    {
      auto castAt = [&]( unsigned id, unsigned ms ) {
        auto it = snowCasts.find( id );
        return it != snowCasts.end() && it->second >= ms && it->second <= ms + 3500;
      };
      if( pull.layout == 70002712 && ( !castAt( 3080, 8400 ) || !castAt( 3111, 19600 ) ||
          !snowCasts.count( 3082 ) || !adds.count( 70002707 ) ) )
        return false;
      if( pull.layout == 70002727 && ( !castAt( 3087, 9200 ) || !castAt( 3088, 15400 ) ||
          !castAt( 3089, 64000 ) || !snowball || !launched || !adds.count( 70002722 ) ) )
        return false;
      if( pull.layout == 70002743 && ( !castAt( 3099, 13800 ) || !castAt( 3095, 26300 ) ||
          !castAt( 3096, 31400 ) || !castAt( 3097, 43400 ) || !castAt( 3103, 59000 ) || !covered ) )
        return false;
    }
    else if( content == 25 )
    {
      auto castAt = [&]( unsigned id, unsigned ms ) {
        auto it = keepCasts.find( id );
        return it != keepCasts.end() && it->second >= ms && it->second <= ms + 3500;
      };
      if( pull.layout == 9250003 && ( !castAt( 2295, 8600 ) || !castAt( 2293, 18900 ) ||
          !keepCasts.count( 2294 ) || !adds.count( 9250010 ) || !adds.count( 9250011 ) ) )
        return false;
      if( pull.layout == 9250002 && ( !shot || !shield || !castAt( 2300, 30300 ) || !adds.count( 9250020 ) ) )
        return false;
      if( pull.layout == 9250001 && ( !twinJoined || !adds.count( 9250004 ) || adds.at( 9250004 )->getHp() != 0 ||
          !keepCasts.count( 2310 ) || !keepCasts.count( 2314 ) ) )
        return false;
    }
    else if( content == 24 )
    {
      Logger::info( "Deepcroft Hard {} pursuit={} arrow={} intercepted={} Edda protected={} groom={}",
                    pull.key, pursued, arrowClear, intercepted, veil, groom );
      auto castAt = [&]( unsigned id, unsigned ms ) {
        auto it = cryptCasts.find( id );
        return it != cryptCasts.end() && it->second >= ms && it->second <= ms + 3500;
      };
      if( pull.layout == 4746722 && ( !pursued || !arrowClear || !castAt( 2393, 35200 ) ) )
        return false;
      if( pull.layout == 4752990 && ( !intercepted || !castAt( 2397, 18600 ) || !adds.count( 4752989 ) ||
          !adds.at( 4752989 )->isAlive() || !adds.count( 4753178 ) || cryptCasts.count( 2398 ) ) )
        return false;
      if( pull.layout == 4753366 && ( !veil || !groom || !castAt( 2406, 5100 ) || !cryptCasts.count( 2407 ) ||
          !killed.count( 4753801 ) ) )
        return false;
    }
    else if( content == 23 )
    {
      Logger::info( "Hullbreaker {} fed={} hunger={} submerged={} sheltered={} crossed={} storm={}",
                    pull.key, fed, hunger, breachSeen, sheltered, crossing, storm );
      if( pull.layout == 4685196 && ( !hunger || !fed || !killed.count( 4719793 ) || !killed.count( 70002301 ) ||
          !islandCasts.count( 2206 ) || islandCasts.at( 2206 ) < 39000 || islandCasts.at( 2206 ) > 45000 ) )
        return false;
      if( pull.layout == 4685199 && ( !breachSeen || !sheltered || !islandCasts.count( 2228 ) ||
          islandCasts.at( 2228 ) < 63700 || islandCasts.at( 2228 ) > 68500 ) )
        return false;
      if( pull.layout == 4724958 )
      {
        if( !crossing || !storm || !islandCasts.count( 2210 ) )
          return false;
        for( unsigned id = 4738419; id <= 4738427; ++id )
          if( !adds.count( id ) || adds.at( id )->isAlive() )
            return false;
      }
    }
    else if( content == 22 )
    {
      Logger::info( "Lost City {} freed={} flakes={} exposed={} transit={}", pull.key, freed, flakes, exposed, transit );
      auto castAt = [&]( unsigned id, unsigned ms ) {
        auto it = cityCasts.find( id );
        return it != cityCasts.end() && it->second >= ms && it->second <= ms + 3500;
      };
      if( pull.layout == 4577658 && ( !castAt( 941, 14000 ) || !adds.count( 4618278 ) || !freed ) )
        return false;
      if( pull.layout == 4619009 && ( !flakes || !cityCasts.count( 1902 ) || !cityCasts.count( 1903 ) ||
          !adds.count( 4635164 ) ) )
        return false;
      if( pull.layout == 4579347 && ( !castAt( 1890, 15600 ) || !castAt( 1893, 34000 ) ||
          !cityCasts.count( 1884 ) || !wrongPair || !exposed || !transit || !adds.count( 4617314 ) ) )
        return false;
    }
    else if( content == 21 )
    {
      auto castAt = [&]( unsigned id, unsigned ms ) {
        auto it = halataliCasts.find( id );
        return it != halataliCasts.end() && it->second >= ms && it->second <= ms + 3500;
      };
      Logger::info( "Halatali {} Manawall {}, Gloam {}, rescued {}", pull.key, manawall, gloam, rescued );
      if( pull.layout == 4600222 && ( !castAt( 2079, 9500 ) || !castAt( 2080, 16100 ) ||
          !castAt( 2075, 26600 ) || !halataliCasts.count( 2077 ) || !manawall ) )
        return false;
      if( pull.layout == 4600223 && ( !castAt( 2102, 10200 ) || !castAt( 2099, 22700 ) ||
          !halataliCasts.count( 2103 ) || !adds.count( 70002101 ) || !gloam ) )
        return false;
      if( pull.layout == 4620363 && ( !adds.count( 4600224 ) || !adds.count( 4620368 ) ||
          !halataliCasts.count( 2128 ) || !halataliCasts.count( 2130 ) || !rescued ) )
        return false;
    }
    else if( content == 20 )
    {
      if( pull.layout == 4598120 && ( crosses != 4 || firstToss < 18000 || firstToss > 21000 || !adds.count( 4598123 ) ) )
        return false;
      if( pull.layout == 4598126 && ( firstCannon < 12000 || firstCannon > 15000 || !surge ||
                                    !adds.count( 4621512 ) || !adds.count( 4621514 ) ) )
        return false;
      if( pull.layout == 4599073 )
      {
        Logger::info( "Gobmachine immunity phases {}, bombs {}, bursts {}", carpets, bombs.size(), detonating.size() );
        if( carpets != 3 || bombs.size() != 54 || detonating.empty() || !adds.count( 4621581 ) || !adds.count( 4621583 ) )
          return false;
      }
    }
    else if( content == 19 )
    {
      auto opened = [ & ]( uint32_t id, unsigned earliest, unsigned latest ) {
        auto cast = manorHardOpener.find( id );
        return cast != manorHardOpener.end() && cast->second >= earliest && cast->second <= latest;
      };
      if( pull.layout == 4498540 && ( !opened( 967, 1200, 1600 ) || !opened( 1696, 11500, 13500 ) ||
                                    !opened( 1697, 23000, 25000 ) || adds.size() != 4 ) )
        return false;
      if( pull.layout == 4505862 && ( !opened( 1705, 11000, 12000 ) || !opened( 1704, 17000, 19000 ) ||
                                    !opened( 1703, 44000, 46000 ) || blades != 4 || lanceCount != 7 || !adds.count( 4505866 ) || !adds.count( 4505872 ) ) )
        return false;
      if( pull.layout == 4509150 && ( !manorHardOpener.count( 1762 ) || !opened( 1714, 8000, 9000 ) || rains != 4 ||
                                    fight->getBNpc( 4509154 ) || fight->getBNpc( 4509152 ) ||
                                    fight->getBNpc( 4509519 ) || fight->getBNpc( 4509151 ) ||
                                    !adds.count( 4509154 ) || !adds.count( 4509152 ) || !adds.count( 4509519 ) ||
                                    !adds.count( 4509151 ) ) )
        return false;
    }
    else if( content == 18 )
    {
      const auto opened = [ & ]( uint32_t id, unsigned ms ) {
        auto it = copperOpener.find( id );
        return it != copperOpener.end() && it->second >= ms - 1200 && it->second <= ms + 1800;
      };
      if( pull.layout == 4497410 && ( !opened( 1679, 6500 ) || !copperOpener.count( 967 ) ||
                                     !adds.count( 4497412 ) || !adds.count( 4497437 ) ) )
        return false;
      if( pull.layout == 4498668 && ( waymakerHits < 2 || !opened( 1682, 42100 ) || !copperOpener.count( 1683 ) ||
                                     !adds.count( 4498690 ) || !adds.count( 4507199 ) || adds.at( 4507199 )->isAlive() ) )
        return false;
      if( pull.layout == 4507086 && ( !opened( 1686, 19500 ) || !copperOpener.count( 1687 ) ||
                                     !copperOpener.count( 1688 ) || !adds.count( 4577644 ) || !adds.count( 4508145 ) ) )
        return false;
    }
    else if( content == 17 )
    {
      auto opened = [&]( uint32_t id, unsigned expected ) {
        auto it = pharosOpener.find( id );
        return it != pharosOpener.end() && it->second >= expected - 500 && it->second <= expected + 600;
      };
      if( pull.layout == 4378133 && ( !opened( 1542, 19900 ) || !opened( 1498, 13800 ) || !opened( 1501, 19900 ) || !pharosOpener.count( 1502 ) ) )
        return false;
      if( pull.layout == 4378134 && ( !broodRage || !hatchling || !opened( 1491, 9000 ) || !pharosOpener.count( 1545 ) || stormStarts.size() < 3 ||
          stormStarts[ 1 ] - stormStarts[ 0 ] != 2400 || stormStarts[ 2 ] - stormStarts[ 1 ] != 2400 ) )
        return false;
      if( pull.layout == 4390603 && !opened( 1672, 11000 ) )
        return false;
      if( pull.layout == 4378135 && ( !opened( 1483, 18900 ) || !opened( 1486, 32000 ) ||
          !pharosOpener.count( 1485 ) || !pharosOpener.count( 1487 ) ) )
        return false;
      const auto sequence = &pull == &pulls.back() ? 255 : &pull - pulls.data() + 1;
      const auto checkpoint = dungeon.getCheckpoint();
      if( area.getDirectorVar( 0 ) != sequence ||
          ( pull.layout == 4378133 && ( !checkpoint || Common::Util::distance( *checkpoint, { -5.f, 90.f, 0.f } ) > 0.1f ) ) ||
          ( pull.layout == 4378134 && ( !checkpoint || Common::Util::distance( *checkpoint, { 0.f, 140.f, 1.f } ) > 0.1f ) ) ||
          ( pull.layout == 4390603 && ( !checkpoint || Common::Util::distance( *checkpoint, { -5.f, 194.f, 0.f } ) > 0.1f ) ) )
        return false;
    }
    else if( content == 20007 )
    {
      Logger::info( "Westwind Optios Rampart={} Fight or Flight={}", optioRampart, optioFightOrFlight );
      if( !westwindFire || !westwindWarning || !westwindImpact || adds.size() != 2 ||
          !optioRampart || !optioFightOrFlight || !dungeon.firebombs().empty() ||
          dungeon.missileWarning() || fight->getBNpc( 4267197 ) || fight->getBNpc( 4267200 ) || fight->getBNpc( 4267205 ) )
        return false;
    }
    else if( content == 20003 )
    {
      if( !blasted || !killed.count( 4246290 ) || !killed.count( 4246291 ) )
        return false;
    }
    else if( content == 9 )
    {
      if( ( pull.layout == 4002742 && ( !doom || !secondPair || owner->hasStatusEffect( 210 ) ) ) ||
          ( pull.layout == 4002814 && ( !clap || !grit || !rockslide || !killed.count( 4312326 ) ) ) ||
          ( pull.layout == 4003478 && ( soloVerges != 3 || !pulse || !vergeLine ) ) ||
          ( pull.layout == 4002827 && !use( "TheScalesofJudgment" ) ) )
        return false;
    }
    else if( content == 12 )
    {
      if( pull.layout == 4090098 && voices < 2 )
        return false;
      if( pull.layout == 4272307 )
      {
        if( !killed.count( 4272313 ) ||
            !dungeon.getCheckpoint() ||
            Common::Util::distance( *dungeon.getCheckpoint(), { -41.f, 4.f, 162.f } ) > 0.1f ||
            !shift( "Shiftingsands_2", { 261.f, 0.f, -14.f } ) ||
            !shift( "Shiftingsands_3", { 293.f, 0.f, -173.f } ) ||
            !shift( "Shiftingsands_4", { -146.f, 0.f, 187.f } ) )
          return false;
      }
      else if( pull.layout == 4090078 )
      {
        if( !shift( "Shiftingsands_5", { -12.f, -4.f, -153.f } ) ||
            !clearPack( "ChimeraPass", { 4271523, 4271525, 4271535, 4271564, 4271565, 4271566, 4271596, 4271597, 4271598 } ) ||
            !dungeon.getCheckpoint() ||
            Common::Util::distance( *dungeon.getCheckpoint(), { -182.f, 0.f, -155.f } ) > 0.1f )
          return false;
      }
    }
    else if( content == 11 )
    {
      auto gateOpen = [&]( const char* name ) {
        auto gate = area.getEObjByName( name );
        return gate && !gate->isCollisionEnabled() && gate->getPermissionInvisibility() != 0 &&
               gate->getState() == 5;
      };
      if( pull.layout == 4000969 )
      {
        const auto checkpoint = dungeon.getCheckpoint();
        if( !checkpoint || std::abs( checkpoint->z - 91.f ) > 0.1f ||
            !gateOpen( "sgbg_r1d1_t1_fwal1" ) )
          return false;
      }
      else if( pull.layout == 4240164 )
      {
        const auto checkpoint = dungeon.getCheckpoint();
        auto gate = area.getEObjByName( "Strongroomgate" );
        if( !checkpoint || std::abs( checkpoint->z + 94.f ) > 0.1f ||
            !gateOpen( "sgbg_r1d1_t1_fwal1_1" ) || !gate ||
            gate->getPermissionInvisibility() != 0 || !gate->isCollisionEnabled() ||
            vigilCannons.size() != 3 || !dungeon.isCurrentObjective( "Strongroomgate" ) ||
            !use( "Strongroomgate" ) )
          return false;
        for( int i = 0; i < 25; ++i )
        {
          clock.advance( 100 );
          auto now = Common::Util::getTimeMs();
          tasks.update( now );
          owner->Chara::update( now );
          players.onUpdate( *owner, now );
        }
        const auto opened = dungeon.getCheckpoint();
        if( !opened || std::abs( opened->z + 217.f ) > 0.1f ||
            dungeon.isCurrentObjective( "Strongroomgate" ) ||
            gate->getPermissionInvisibility() == 0 || gate->isCollisionEnabled() )
          return false;
      }
      else if( pull.layout == 4001014 )
      {
        const auto checkpoint = dungeon.getCheckpoint();
        if( !checkpoint || std::abs( checkpoint->z + 217.f ) > 0.1f )
          return false;
      }
    }
    else if( content == 13 )
    {
      if( pull.layout == 70001301 )
      {
        if( !eyeLight || !cursedGaze || !dreadGaze || eyeAdds.size() != 8 ||
            !shift( "Magitektransporter", { -216.f, -17.f, 16.f } ) ||
            !clearPack( "Deepvoid", { 4002230, 4333798, 4333800, 4333801, 4321740, 4321741 } ) ||
            !crossDoor( { -111.f, -23.4f, 0.f } ) )
          return false;
      }
      else if( pull.layout == 70001302 )
      {
        if( !doubleSmash || !elbowDrop || !damageUp || ledgeSlaves.size() != 4 ||
            !shift( "Magitektransporter_1", { -36.f, -18.f, -162.f } ) ||
            !clearPack( "LastHold", { 4002652, 4002653, 4002659, 4002660, 4002663 } ) ||
            !terminal( "MagitekterminalVIII" ) || !terminal( "MagitekterminalIX" ) ||
            dungeon.isCurrentObjective( "MagitekterminalVIII" ) || dungeon.isCurrentObjective( "MagitekterminalIX" ) ||
            !dungeon.getCheckpoint() ||
            Common::Util::distance( *dungeon.getCheckpoint(), { 17.f, -16.f, -143.f } ) > 0.1f )
          return false;
      }
      else if( shieldCrystals.size() != 3 || !pitch || !shieldRepeat || !finalDesolation || !damageUp )
        return false;
    }
    else if( content == 5 )
    {
      auto opened = [&]( uint32_t action, unsigned earliest, unsigned latest ) {
        auto it = valeOpener.find( action );
        return it != valeOpener.end() && it->second >= earliest && it->second <= latest;
      };
      if( pull.layout == 4021158 && ( !opened( 1033, 25000, 30000 ) || !dustPair || !cleansed ) )
        return false;
      if( pull.layout == 3757607 && ( !opened( 1035, 15000, 19000 ) || !opened( 629, 25000, 30000 ) ||
          !opened( 628, 47000, 55000 ) || !valeOpener.count( 631 ) ) )
        return false;
      if( pull.layout == 3748961 && ( !opened( 1037, 8000, 12000 ) || !opened( 1038, 20000, 25000 ) ||
          !opened( 1081, 56000, 65000 ) || !valeOpener.count( 1036 ) || !valeOpener.count( 1039 ) ||
          !cleansed || !germinate || adds.size() < 5 ) )
        return false;
      const auto checkpoint = dungeon.getCheckpoint();
      if( pull.layout == 4021158 && ( !checkpoint || Common::Util::distance( *checkpoint, { -158.f, -30.f, -142.f } ) > 0.1f ) )
        return false;
      if( pull.layout == 3757607 && ( !checkpoint || Common::Util::distance( *checkpoint, { -403.f, -33.f, -125.f } ) > 0.1f ) )
        return false;
    }
    else if( content == 6 )
    {
      if( pull.layout == 3633770 && ( !use( "Greenkey" ) || !use( "IvyDoor" ) ||
          !use( "Yellowkey" ) || !use( "CarnationDoor" ) ) )
        return false;
      if( pull.layout == 3633631 && ( !iceSpikes || !use( "Bloodyparchment" ) || !use( "Sealedbarrier" ) ) )
        return false;
      if( pull.layout == 3632938 && ( !stoneskin || adds.size() != 5 || !lamps || dungeon.nearestLamp( owner->getPos() ) ) )
        return false;
    }
    else if( content == 8 )
    {
      if( ( pull.layout == 3992765 && !whistled ) || ( pull.layout == 4102301 && !bangToss ) ||
          ( pull.layout == 3997806 && ( !killed.count( 4107077 ) || !boss->isAlive() ||
                                      boss->getLayoutId() != 3977798 || boss->getHpPercent() > 70 ) ) )
        return false;
      if( ( pull.layout == 3992765 && !use( "RunstopGutgate" ) ) ||
          ( pull.layout == 4102301 && !use( "RunstopBackgate" ) ) ||
          ( pull.layout == 3997806 && ( !use( "LongstopHeadgate" ) || !use( "LongstopGutgate" ) ) ) ||
          ( pull.layout == 3977791 && ( !dragonBreath || !toxicVomit || !pools || !dungeon.toxicPools().empty() ) ) )
        return false;
      if( pull.layout == 3992765 )
      {
        const auto count = dungeon.getCoffers( *owner ).size();
        owner->setPos( { 63.f, 3.f, -60.f }, false );
        dungeon.update( Common::Util::getTimeMs() );
        auto ally = area.getActiveBNpcByLayoutId( 4000410 );
        if( !ally )
          return false;
        ally->takeDamage( ally->getHp(), false );
        dungeon.update( Common::Util::getTimeMs() );
        for( auto layout : { 3977704u, 3977705u } )
          if( auto enemy = area.getActiveBNpcByLayoutId( layout ) )
            enemy->takeDamage( enemy->getHp(), false );
        dungeon.update( Common::Util::getTimeMs() );
        if( dungeon.getCoffers( *owner ).size() != count || area.getDirectorVar( 0 ) != 3 )
          return false;
      }
    }
    else if( pull.layout == 3642541 )
    {
      if( !poison || !use( "Magitekphotocell" ) || !use( "Magitekphotocell_1" ) ||
          !use( "Magitekphotocell_2" ) || !use( "Magitekphotocell_3" ) || !use( "Magitekphotocell_10" ) ||
          !use( "Magitekterminal" ) || area.getDirectorVar( 0 ) != 1 || area.getDirectorVar( 1 ) != 1 )
        return false;
    }
    else if( pull.layout == 3642543 )
    {
      // Carry one spare through the first gate and collect the other three through real interactions.
      if( !poison || !killed.count( 3656529 ) || !killed.count( 3656507 ) || !use( "Magitekphotocell_9" ) ||
          !use( "Magitekphotocell_11" ) || !use( "Magitekphotocell_12" ) ||
          !use( "Magitekterminal_1" ) || area.getDirectorVar( 0 ) || area.getDirectorVar( 1 ) != 3 ||
          !use( "Abacinationchamberdoor" ) || area.getDirectorVar( 1 ) != 7 )
        return false;
    }
    else if( !web || !killed.count( 3862492 ) || !killed.count( 3656506 ) ||
             !killed.count( 3656508 ) || !killed.count( 3656509 ) || !killed.count( 3877515 ) )
      return false;
  }
  return area.getState() == InstanceContentState::DutyFinished && !area.getEObjByName( "Exit" )->getPermissionInvisibility();
}

// Hold two companions in the same line on purpose. The ordinary party test
// should dodge, so a clear alone cannot verify the knockback or the fall.
static bool testLandslide( InstanceContent& area, const Entity::PlayerPtr& owner, const Entity::PlayerPtr& tank,
                           const Entity::PlayerPtr& archer, const Entity::PlayerPtr& healer, SimulationClock::Scope& clock )
{
  auto& tasks = Common::Service< Manager::TaskMgr >::ref();
  auto& players = Common::Service< Manager::PlayerMgr >::ref();
  auto& actions = Common::Service< Manager::ActionMgr >::ref();
  auto fight = area.getEncounter( "Titan" );
  const bool hard = area.getInstanceContentId() == 20005;
  auto boss = fight->getBNpc( hard ? 4145873 : 4039257 );
  area.movePlayerToEntrance( *owner );
  clock.advance( 200 );
  players.onUpdate( *owner, Common::Util::getTimeMs() );
  for( const auto& member : { owner, tank, archer, healer } )
    if( std::cos( member->getRot() ) > -0.99f )
    {
      Logger::error( "Titan entrance facing failed for {} at {}", member->getId(), member->getRot() );
      return false;
    }
  owner->setPos( { 5, 0, 0 }, false );
  fight->onEnterRange( owner );
  owner->addInRangeActor( boss );
  boss->addInRangeActor( owner );
  {
    using namespace Sapphire::Network::Packets;
    Network::GameConnection connection( std::make_shared< Network::Hive >(), nullptr );
    FFXIVARR_PACKET_RAW packet{};
    const auto header = sizeof( FFXIVARR_IPC_HEADER );
    packet.data.resize( header + 40 );
    packet.data[ 2 ] = 0x78;
    packet.data[ 3 ] = 0x02;
    const Common::Vector3 step{ 6, 0, 0 };
    std::memcpy( packet.data.data() + header + 16, &step, sizeof( step ) );
    owner->addStatusEffect( StatusEffect::make_StatusEffect( 292, boss, owner, 0, 3000 ) );
    connection.moveHandler( packet, *owner );
    if( owner->getPos().x != 5.f )
      return false;
    owner->removeSingleStatusEffectById( 292 );
    connection.moveHandler( packet, *owner );
    if( owner->getPos().x != step.x )
      return false;
    Logger::info( "Titan Fetters blocked instance movement and released the player" );
  }
  for( int i = 0; i < 20; ++i )
  {
    clock.advance( 100 );
    players.onUpdate( *owner, Common::Util::getTimeMs() );
  }
  boss->aggro( owner );
  boss->setOwner( owner );
  const auto claim = boss->getFirstAttack();
  boss->setHp( boss->getMaxHp() * ( hard ? 90 : 80 ) / 100 );
  fight->update( Common::Util::getTimeMs() );
  if( fight->outsidePlatform( { 0, 0, 24 } ) || fight->getSafeRadius() || !boss->hasFlag( Entity::Untargetable ) )
    return false;
  auto advance = [&]( int ticks ) {
    while( ticks-- )
    {
      clock.advance( 100 );
      const auto now = Common::Util::getTimeMs();
      boss->Chara::update( now );
      tasks.update( now );
    }
  };
  auto fly = [&]( int ticks ) {
    while( ticks-- )
    {
      advance( 1 );
      fight->update( Common::Util::getTimeMs() );
    }
  };
  const auto launch = boss->getPos();
  const auto spawnId = owner->getSpawnIdForActorId( boss->getId() );
  auto sameActor = [&] {
    const auto current = boss->getFirstAttack();
    return owner->hasSpawnedActor( boss->getId() ) && owner->getSpawnIdForActorId( boss->getId() ) == spawnId &&
           claim.type && current.type == claim.type && current.id == claim.id && boss->hateListHasActor( owner );
  };
  fly( 5 );
  if( !sameActor() || boss->hasFlag( Entity::Invisible ) || Common::Util::distance( boss->getPos(), launch ) > 0.1f )
    return false;
  fly( 1 );
  if( !sameActor() || !boss->hasFlag( Entity::Invisible ) || Common::Util::distance( boss->getPos(), launch ) > 0.1f )
    return false;
  fly( 24 );
  if( !sameActor() || !boss->hasFlag( Entity::Invisible ) || fight->getSafeRadius() != 23.f ||
      !boss->getCurrentAction() || boss->getCurrentAction()->getId() != 651 )
    return false;
  fly( 29 );
  // No early model at the center, even during the last tick of the cast.
  if( !sameActor() || !boss->hasFlag( Entity::Invisible ) || !boss->hasFlag( Entity::Untargetable ) ||
      !boss->getCurrentAction() || Common::Util::distance( boss->getPos(), fight->getPos() ) > 0.1f ||
      std::abs( boss->getCurrentAction()->getPos().y - fight->getPos().y ) > 0.1f )
    return false;
  fly( 3 );
  if( !sameActor() || boss->hasFlag( Entity::Invisible | Entity::Untargetable ) ||
      !boss->hasFlag( Entity::Immobile ) || boss->getCurrentAction() )
    return false;
  fly( 17 );
  if( !sameActor() || !fight->outsidePlatform( { 0, 0, 24 } ) ||
      fight->outsidePlatform( { 0, 0, 23 } ) )
    return false;

  boss->setPos( { 0, 0, 0 } );
  owner->setPos( { 0, 0, 4 }, false );
  tank->Chara::setPos( { 0, 0, 3 }, false );
  archer->Chara::setPos( { 0, 0, 5.2f }, false );
  healer->Chara::setPos( { 6, 0, 12 }, false );
  boss->setRot( 1.5f ); // Aim from the selected player even when Titan was facing elsewhere.
  const auto hp = owner->getHp();
  Action::ActionResult stun( tank, boss );
  stun.applyStatusEffect( 2, 6000, *tank, 0, false, false );
  if( !actions.handleTargetedAction( *boss, 650, archer->getId(), 0 ) )
    return false;
  auto line = boss->getCurrentAction();
  stun.execute();
  if( !line || line->isInterrupted() || boss->hasStatusEffect( 2 ) ||
      CompanionCombat::interruptAction( *tank, *boss, {}, Common::Util::getTimeMs() ) )
    return false;
  if( line->getTargetId() != boss->getId() ||
      Common::Util::distance( line->getPos(), boss->getPos() ) > 0.01f ||
      !line->coversPosition( { 0, 0, 0.1f } ) || line->coversPosition( { 0, 0, -0.1f } ) ||
      !line->coversPosition( { 2.99f, 0, 8 } ) || line->coversPosition( { 3.01f, 0, 8 } ) )
    return false;
  const auto omen = ActorCastPacket( *line ).data();
  if( omen.Target != boss->getId() || std::abs( omen.Dir ) > 0.001f ||
      omen.TargetPos[ 0 ] != Common::Util::floatToUInt16( boss->getPos().x ) ||
      omen.TargetPos[ 2 ] != Common::Util::floatToUInt16( boss->getPos().z ) )
    return false;
  for( int i = 0; i < 40 && owner->getHp() == hp; ++i )
    advance( 1 );
  if( healer->getPos().x != 6.f )
    return false;
  // Run real party movement during the slide. Navigation must not snap
  // either actor back onto the old path or drop the archer mid-slide.
  for( int i = 0; i < 6; ++i )
  {
    fly( 1 );
    OfflineParty::update( *owner, Common::Util::getTimeMs() );
  }
  Logger::info( "Titan platform Landslide check, tank z={} archer z={} alive={} owner z={} hp={}/{}",
                tank->getPos().z, archer->getPos().z, archer->isAlive(), owner->getPos().z, owner->getHp(), hp );
  if( !tank->isAlive() || std::abs( tank->getPos().z - 23.f ) > 0.3f ||
      !archer->isAlive() || std::abs( archer->getPos().z - 25.2f ) > 0.1f ||
      std::abs( archer->getPos().y ) > 0.1f ||
      owner->getHp() >= hp || owner->getPos().z != 4.f )
    return false;
  // The same horizontal endpoint can mean a collision or a fall. The client
  // reports height, while the virtual archer needs server-side gravity.
  owner->setPos( { 0, 0, 25.2f }, false );
  fly( 7 );
  if( !owner->isAlive() || !tank->isAlive() || archer->isAlive() || !fight->belowPlatform( archer->getPos() ) ||
      Action::Resurrection::canTarget( *healer, *archer ) )
    return false;
  owner->setPos( { 0, -4.f, 25.2f }, false );
  fight->update( Common::Util::getTimeMs() );
  if( owner->isAlive() )
    return false;
  fight->reset();
  return !fight->outsidePlatform( archer->getPos() );
}

static InstanceContentPtr createPartyInstance( uint32_t content )
{
  for( const auto& [ id, row ] : Common::Service< Data::ExdData >::ref().getRows< Excel::ContentFinderCondition >() )
    if( row->data().InstanceContentId == content )
    {
      auto zone = Common::Service< Manager::TerritoryMgr >::ref().createInstanceContent( id );
      return zone ? zone->getAsInstanceContent() : nullptr;
    }
  return nullptr;
}

bool OfflinePartyTest::testLightParty( uint32_t content, bool testFall, bool testBreaks )
{
  SimulationClock::Scope clock( Common::Util::getTimeMs() );
  auto& mgr = Common::Service< Manager::TerritoryMgr >::ref();
  auto& players = Common::Service< Manager::PlayerMgr >::ref();
  auto& tasks = Common::Service< Manager::TaskMgr >::ref();
  auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
  auto& actions = Common::Service< Manager::ActionMgr >::ref();
  auto trial = createPartyInstance( content );
  if( !trial )
    return false;
  auto fight = trial->getControllerEncounter();
  auto boss = content == 20001 ? fight->getBNpc( 4126276 ) : nullptr;
  auto owner = Entity::make_Player();
  owner->setId( FIRST_COMPANION_ID - 2 );
  owner->m_characterId = 127;
  std::strcpy( owner->m_name, "Trial Lancer" );
  owner->initInventory();
  owner->setLookAt( Common::CharaLook::Race, 1 );
  owner->setLookAt( Common::CharaLook::Tribe, 1 );
  owner->setClassJob( Common::ClassJob::Lancer );
  const bool full = content == 20007 || content == 15 || content == 16;
  owner->setLevel( content == 10 || content == 14 || content == 17 || content == 18 || content == 19 || content == 20 || content == 21 || content == 22 || content == 23 || content == 24 || content == 25 || content == 27 || content == 26 || content == 28 || content == 15 || content == 16 ? 50 : full ? 49 : content == 1 ? 24 : content == 6 ? 28 : content == 8 ? 32 :
                   content == 20002 ? 34 : content == 20003 ? 44 : content == 20005 ? 50 : content == 9 ? 35 :
                   content == 12 ? 38 : content == 11 ? 41 : content == 13 ? 44 : content == 5 ? 47 : 20 );
  owner->setTp( 1000 );
  owner->setIsLogin( false );
  owner->setConnected( true );
  owner->setLoadingComplete( true );
  auto zone = mgr.getTerritoryByTypeId( 148 );
  owner->setTerritoryId( zone->getGuId() );
  owner->setTerritoryTypeId( zone->getTerritoryTypeId() );
  equipAdventurer( *owner, {} );
  players.m_playerMapById[ owner->getId() ] = owner;
  if( full )
  {
    // Two tanks, two healers and four damage dealers including the owner.
    OfflineRoster::Lineup team{};
    const int jobs[] = { 1, 5, 6, 3, 2, 7, 6 };
    for( size_t i = 0; i < team.size(); ++i )
    {
      team[ i ] = { jobs[ i ], static_cast< int >( i % 6 ) + 1, true, OfflineRoster::suggestions[ i ] };
      OfflineRoster::applyDefaults( team[ i ] );
    }
    persist( partyFolder + "127.party", OfflineRoster::write( team ) );
  }
  else
    persist( partyFolder + "127.party", "1 5 6" );
  if( !loginAndCall( *owner, Common::Util::getTimeMs() ) )
    return false;
  auto tank = find( FIRST_COMPANION_ID );
  auto archer = find( FIRST_COMPANION_ID + 1 );
  auto healer = find( FIRST_COMPANION_ID + 2 );
  if( !tank || !archer || !healer || !beginDuty( *owner, full ? 0x7f : 7 ) || !trial->bindPlayer( owner->getId(), full ? 8 : 4 ) )
  {
    Logger::error( "Light party setup failed for content {}", content );
    return false;
  }
  owner->setTerritoryId( trial->getGuId() );
  owner->setTerritoryTypeId( trial->getTerritoryTypeId() );
  owner->setPos( boss ? boss->getPos() + Common::Vector3{ -3, 0, 0 } : trial->getEObjByName( "Entrance" )->getPos(), false );
  trial->pushActor( owner );
  trial->setState( InstanceContentState::DutyInProgress );
  if( testBreaks )
  {
    clock.advance( 200 );
    players.onUpdate( *owner, Common::Util::getTimeMs() );
    owner->addInRangeActor( boss );
    boss->addInRangeActor( owner );
    fight->onEnterRange( owner );
    trial->onUpdate( Common::Util::getTimeMs() );
    auto gauge = trial->getLimitBreak( *owner );
    auto failBreak = []( int line ) {
      Logger::error( "Party Limit Break failed at line {}", line );
      return false;
    };
    if( !gauge || gauge->members.size() != 4 || trial->getLimitBreak( *archer ) != gauge ||
        actions.handleTargetedAction( *owner, 200, boss->getId(), 0 ) )
      return failBreak( __LINE__ );
    gauge->amount = 10000;
    if( actions.handleTargetedAction( *owner, 201, boss->getId(), 0 ) ||
        actions.handleTargetedAction( *owner, 4238, boss->getId(), 0 ) ||
        !actions.handleTargetedAction( *owner, 200, boss->getId(), 0 ) ||
        gauge->caster != owner->getId() || actions.handleTargetedAction( *archer, 4238, boss->getId(), 0 ) )
      return failBreak( __LINE__ );
    auto cast = owner->getCurrentAction();
    if( !cast || cast->getId() != 200 )
      return failBreak( __LINE__ );
    cast->interrupt();
    owner->setCurrentAction( nullptr );
    if( gauge->caster || gauge->amount != 10000 || !actions.handleTargetedAction( *owner, 200, boss->getId(), 0 ) )
      return failBreak( __LINE__ );
    cast = owner->getCurrentAction();
    cast->execute();
    owner->setCurrentAction( nullptr );
    if( gauge->caster || gauge->amount || cast->getHitCharas().size() != 1 || cast->getHitCharas().front() != boss )
      return failBreak( __LINE__ );
    owner->setClassJob( Common::ClassJob::Thaumaturge );
    gauge->amount = 10000;
    if( actions.handleTargetedAction( *owner, 203, boss->getId(), 0 ) )
      return failBreak( __LINE__ );
    actions.handlePlacedAction( *owner, 203, boss->getPos(), 0 );
    cast = owner->getCurrentAction();
    if( !cast || cast->getId() != 203 )
      return failBreak( __LINE__ );
    cast->execute();
    owner->setCurrentAction( nullptr );
    if( gauge->amount || cast->getHitCharas().empty() )
      return failBreak( __LINE__ );
    owner->setClassJob( Common::ClassJob::Archer );
    gauge->amount = 10000;
    if( !actions.handleTargetedAction( *owner, 4238, boss->getId(), 0 ) )
      return failBreak( __LINE__ );
    cast = owner->getCurrentAction();
    cast->execute();
    owner->setCurrentAction( nullptr );
    if( gauge->amount || cast->getHitCharas().empty() )
      return failBreak( __LINE__ );
    owner->setClassJob( Common::ClassJob::Conjurer );
    gauge->amount = 10000;
    if( !actions.handleTargetedAction( *owner, 206, owner->getId(), 0 ) )
      return failBreak( __LINE__ );
    cast = owner->getCurrentAction();
    cast->execute();
    owner->setCurrentAction( nullptr );
    if( gauge->amount || cast->getHitCharas().size() != 4 )
      return failBreak( __LINE__ );
    owner->setClassJob( Common::ClassJob::Gladiator );
    gauge->amount = 10000;
    if( !actions.handleTargetedAction( *owner, 197, owner->getId(), 0 ) || gauge->amount || gauge->caster )
      return failBreak( __LINE__ );
    tasks.update( Common::Util::getTimeMs() ); // Move newly queued hits out of the deferred list.
    clock.advance( 5000 );
    tasks.update( Common::Util::getTimeMs() );
    if( !owner->hasStatusEffect( 194 ) || !archer->hasStatusEffect( 194 ) )
      return failBreak( __LINE__ );
    logout( *owner );
    trial->removeActor( owner );
    players.m_playerMapById.erase( owner->getId() );
    mgr.removeTerritoryInstance( trial->getGuId() );
    Logger::info( "Shared Limit Break reservation, interruption and five role actions passed" );
    return true;
  }
  if( content != 20001 )
  {
    const bool passed = testFall ? testLandslide( *trial, owner, tank, archer, healer, clock ) :
                                   testDungeonParty( *trial, owner, tank, clock );
    logout( *owner );
    trial->removeActor( owner );
    players.m_playerMapById.erase( owner->getId() );
    mgr.removeTerritoryInstance( trial->getGuId() );
    return passed;
  }
  auto helper = fight->getBNpc( 4126284 );
  fight->onEnterRange( owner );
  bool nail = false, assisted = false, hellfire = false, tanked = false;
  unsigned lastEruption = 0;
  unsigned nailAt = 0, brokenAt = 0, hellfireAt = 0, eruptionAt = 0, innerAt = 0, outerAt = 0;
  std::set< uint32_t > eruptions;
  unsigned elapsed = 0;
  World::Action::ActionPtr fire;
  std::set< uint32_t > expected;
  unsigned losses = 0;
  for( ; elapsed < 300000 && trial->getState() == InstanceContentState::DutyInProgress; elapsed += 100 )
  {
    clock.advance( 100 );
    const auto now = Common::Util::getTimeMs();
    tasks.update( now );
    if( auto nav = trial->getNaviProvider() )
      nav->update( 0.1f );
    auto spike = fight->getBNpc( 4126281 );
    for( const auto& mob : { boss, helper, spike } )
      if( mob && mob->isAlive() )
      {
        if( !owner->isInRangeSet( mob ) )
        {
          owner->addInRangeActor( mob );
          mob->addInRangeActor( owner );
        }
        mob->update( now );
      }
    scripts.onInstanceUpdate( *trial, now );
    if( !nailAt && spike )
    {
      if( spike->getMaxHp() != 1780 )
        return false;
      nailAt = elapsed;
    }
    if( !brokenAt && trial->getDirectorVar( 0 ) == 1 )
      brokenAt = elapsed;
    if( auto action = boss->getCurrentAction(); action && action->getId() == 458 )
    {
      if( !hellfireAt )
        hellfireAt = elapsed;
      fire = action;
      expected.clear();
      for( const auto& player : { owner, tank, archer, healer } )
        if( player->isAlive() )
          expected.insert( player->getId() );
    }
    if( fire && boss->getCurrentAction() != fire )
    {
      std::set< uint32_t > hits;
      for( const auto& hit : fire->getHitCharas() )
        hits.insert( hit->getId() );
      hellfire = trial->getDirectorVar( 0 ) == 1 && !expected.empty() && hits == expected;
      Logger::info( "Ifrit Hellfire {} hits, HP {}/{}/{}/{}", hits.size(), owner->getHp(), tank->getHp(), archer->getHp(), healer->getHp() );
      fire.reset();
    }
    if( trial->getState() == InstanceContentState::DutyFinished )
      break;
    if( elapsed == 2000 )
    {
      boss->aggro( owner );
      owner->setTargetId( boss->getId() );
      owner->setStance( Common::Active );
      owner->setAutoattack( true );
    }
    // Walk into melee range and step out of floor warnings. Never warp to the boss.
    const auto here = owner->getPos();
    // The Nail needs both damage dealers. Keep the tank on Ifrit and
    // verify that a companion joins the attack before the deadline.
    const auto target = spike && fight->isPriorityTarget( *spike ) ? spike : boss;
    if( target == spike && spike->hateListHasActor( archer ) )
      assisted = true;
    if( elapsed >= 2000 && owner->getTargetId() != target->getId() )
      owner->setTargetId( target->getId() );
    auto dest = target->getPos();
    const float reach = target->getRadius() + 2.5f;
    if( Common::Util::distance( here, dest ) <= reach )
      dest = here;
    auto unsafe = [&]( const Common::Vector3& point ) {
      for( const auto& sub : helper->getSubActors() )
        if( sub.pAction && sub.pAction->coversPosition( point ) )
          return true;
      return false;
    };
    if( unsafe( here ) )
    {
      float nearest = 100.f;
      for( int x = -20; x <= 20; x += 2 )
        for( int z = -20; z <= 20; z += 2 )
        {
          Common::Vector3 point{ float( x ), 0.f, float( z ) };
          const float distance = Common::Util::distance( here, point );
          if( distance < nearest && x * x + z * z <= 400 && !unsafe( point ) )
          {
            dest = point;
            nearest = distance;
          }
        }
    }
    else if( unsafe( dest ) )
      dest = here;
    auto distance = Common::Util::distance( here, dest );
    if( distance > 0.01f )
      owner->setPos( here + ( dest - here ) * std::min( 1.f, 0.6f / distance ), false );
    owner->Chara::update( now );
    players.onUpdate( *owner, now );
    if( elapsed >= 2000 && elapsed % 2500 == 2000 && owner->isAlive() && target->isAlive() &&
        Common::Util::distance( owner->getPos(), target->getPos() ) <= reach &&
        target->getInvincibilityType() != Common::InvincibilityIgnoreDamage )
    {
      owner->face( target->getPos() );
      actions.handleTargetedAction( *owner, 75, target->getId(), 0 );
    }
    nail |= spike && spike->isAlive();
    tanked |= elapsed >= 15000 && boss->hateListGetHighest() == tank && boss->getTargetId() == tank->getId();
    unsigned plumes = 0;
    for( const auto& sub : helper->getSubActors() )
      if( sub.pAction )
      {
        if( sub.pAction->getId() == 733 )
        {
          if( !nail && eruptions.insert( sub.pAction->getResultId() ).second )
          {
            const unsigned gap = eruptions.size() == 2 ? 19300 : 16500;
            if( lastEruption && ( elapsed - lastEruption < gap - 200 || elapsed - lastEruption > gap + 200 ) )
            {
              Logger::error( "Ifrit Eruption interval {} ms, expected {}", elapsed - lastEruption, gap );
              return false;
            }
            lastEruption = elapsed;
          }
          if( hellfireAt && !eruptionAt )
            eruptionAt = elapsed;
        }
        plumes += sub.pAction->getId() == 734;
      }
    if( plumes == 4 && !innerAt )
      innerAt = elapsed;
    if( plumes == 8 && !outerAt )
      outerAt = elapsed;
    if( !losses && ( !tank->isAlive() || !archer->isAlive() || !healer->isAlive() ) )
    {
      Logger::info( "Ifrit loss at {} boss {} HP {}/{}/{}/{}", elapsed, boss->getHp(), owner->getHp(), tank->getHp(), archer->getHp(), healer->getHp() );
      ++losses;
    }
    if( !owner->isAlive() || fight->getBNpc( 4126276 ) != boss )
      break;
  }
  const bool clear = trial->getState() == InstanceContentState::DutyFinished && trial->getEObjByName( "Exit" ) &&
                     !fight->getBNpc( 4126284 ) && !fight->getBNpc( 4126281 );
  Logger::info( "Ifrit trial {}ms clear={} tanked={} nail={} hellfire={} early eruptions={} inner={} outer={} HP={}/{}/{}/{}",
    elapsed, clear, tanked, nail, hellfire, eruptions.size(), innerAt != 0, outerAt != 0,
    owner->getHp(), tank->getHp(), archer->getHp(), healer->getHp() );
  logout( *owner );
  trial->removeActor( owner );
  players.m_playerMapById.erase( owner->getId() );
  mgr.removeTerritoryInstance( trial->getGuId() );
  Logger::info( "Ifrit timings (ms) Nail {} broken {} Hellfire {} Eruption {} inner {} outer {}",
                nailAt, brokenAt, hellfireAt, eruptionAt, innerAt, outerAt );
  return clear && tanked && nail && assisted && hellfire && eruptions.size() >= 2 && innerAt && outerAt &&
         brokenAt > nailAt && brokenAt - nailAt <= 35000 &&
         hellfireAt - brokenAt >= 1300 && hellfireAt - brokenAt <= 3900 &&
         eruptionAt - hellfireAt >= 14200 && eruptionAt - hellfireAt <= 15100 &&
         innerAt - eruptionAt >= 8500 && innerAt - eruptionAt <= 9200 &&
         outerAt - innerAt >= 8100 && outerAt - innerAt <= 8500;
}

bool Tests::testParty( const Common::Vector3& start )
{
  return OfflinePartyTest::run( start );
}

bool OfflinePartyTest::testAdventurerGear()
{
  using namespace Sapphire::Common;
  auto& exd = Service< Data::ExdData >::ref();
  auto pOwner = Entity::make_Player();
  pOwner->setId( FIRST_COMPANION_ID - 1 );
  pOwner->initSpawnIdQueue();

  // The Guardian Corps and Bohemian coats use opposite models. The sixth
  // race flag immediately precedes the packed item flags in the 3.3 sheet.
  const auto coat = exd.getRow< Excel::Item >( 6041 )->data();
  const auto jacket = exd.getRow< Excel::Item >( 6045 )->data();
  if( !coat.ConditionRace[ 5 ] || coat.ConditionMale || !coat.ConditionFemale || !coat.OnlyOne ||
      !jacket.ConditionMale || jacket.ConditionFemale || exd.getRow< Excel::Item >( 3015 )->data().OnlyOne )
    return false;

  constexpr uint32_t visitorId = 0x1ffe0020;
  constexpr auto job = static_cast< uint8_t >( ClassJob::Thaumaturge );
  for( uint8_t race = 1; race <= OfflineRoster::races.size(); ++race )
  {
    for( uint8_t gender = 0; gender < 2; ++gender )
    {
      for( uint8_t level : { 1, 16, 60 } )
      {
        auto pActor = createAdventurer( *pOwner, visitorId + gender, "Test Visitor", race, job, level );
        PlayerSpawnPacket spawn( *pActor, *pOwner );
        const auto& data = spawn.data();
        if( data.Customize[ CharaLook::Race ] != race || data.Customize[ CharaLook::Gender ] != gender )
          return false;
        for( auto slot : { Head, Body, Hands, Legs, Feet } )
        {
          auto pItem = pActor->getItemAt( GearSet0, slot );
          if( !pItem )
            return false;
          const auto item = exd.getRow< Excel::Item >( pItem->getId() )->data();
          if( !item.ConditionRace[ race - 1 ] || !( gender ? item.ConditionFemale : item.ConditionMale ) ||
              !item.ModelId || data.Equipment[ pActor->equipSlotToModelSlot( slot ) ] != item.ModelId )
            return false;
        }
      }
    }
  }

  // A previously pinned, incompatible coat stays in the bag after reloading.
  const auto path = partyFolder + "legacy-visitor.gear";
  persist( path, "XIVGEAR2 1 1 7 16\n6041\n7 3 1\n" );
  CompanionGear gear;
  if( !gear.load( path, 123, 0 ) )
    return false;
  auto pActor = createAdventurer( *pOwner, visitorId, "Test Visitor", 1, job, 16 );
  refreshStats( *pActor, gear );
  auto pBody = gear.getEquipped()->getItem( Body );
  auto pSaved = gear.getBag()->getItem( 0 );
  if( !pSaved || pSaved->getId() != 6041 || !pBody || pBody->getId() == 6041 || gear.select( *pActor, 1, false ) )
    return false;
  Logger::info( "Visitor gear, spawn models and saved outfits passed for all races and genders" );
  return true;
}

static void resolveHits()
{
  auto& taskMgr = Common::Service< Manager::TaskMgr >::ref();
  taskMgr.update( Common::Util::getTimeMs() );
  taskMgr.update( Common::Util::getTimeMs() + 301 );
}

static bool testFieldProfiles( const Sapphire::Territory& zone )
{
  auto spawn = [&]( uint32_t territory, uint32_t name, uint32_t base, uint32_t layout, uint8_t level, bool special = false ) {
    auto info = std::make_shared< Common::BNpcCacheEntry >();
    info->NameId = name;
    info->BaseId = base;
    info->instanceId = layout;
    info->Level = level;
    info->WanderingRange = 6;
    info->Nonpop = special;
    auto mob = std::make_shared< Entity::BNpc >( 0x4ffffffa, info, zone );
    mob->setTerritoryTypeId( territory );
    AI::EnemySkills::configureSpawn( *mob );
    return mob;
  };
  auto archer = spawn( 138, 559, 776, 4125262, 48 );
  auto device = spawn( 138, 2530, 2835, 4633157, 44 );
  auto caster = spawn( 152, 65, 763, 1136225, 43 );
  if( archer->getAutoAttackId() != 873 || archer->getCombatRange() != 18.f ||
      device->getAutoAttackId() || !device->hasFlag( Entity::Immobile ) || !device->hasFlag( Entity::NoRoam ) ||
      device->hasFlag( Entity::AutoAttackDisabled ) || caster->getAutoAttackId() || caster->hasFlag( Entity::Immobile ) ||
      spawn( 134, 405, 118, 3929829, 5 )->getAutoAttackId() != 872 ||
      spawn( 138, 559, 776, 4125262, 48, true )->getAutoAttackId() != 7 )
    return false;
  // An actor outside every client's range still receives server-side effects.
  if( !caster->getMaxMp() || !caster->getInRangePlayerIds( true ).empty() )
    return false;
  caster->setMp( 0 );
  auto restore = std::make_shared< Action::ActionResult >( caster, caster );
  restore->restoreMP( 1 );
  ActionIntegrityTask unseen( 1, caster, caster, { restore }, 0 );
  unseen.execute();
  if( caster->getMp() != 1 )
    return false;

  AI::EnemySkills ballista;
  ballista.begin( 138, 2530, 2835, 4633157, 44 );
  if( ballista.ready( 100, 100, 20 ) || ballista.ready( 1600, 100, 41 ) )
    return false;
  auto shot = ballista.ready( 1850, 100, 20 );
  if( !shot || shot->id != 2138 || shot->self || shot->castMs != 3000 )
    return false;
  Logger::info( "Field weapons, spellcasters, stationary defenses and special-spawn exclusions passed" );
  return true;
}

static bool testEnemySkills( const Entity::BNpcPtr& pHostile, const Entity::PlayerPtr& pOwner,
                             const Entity::PlayerPtr& pDefender )
{
  const auto tankPosition = pDefender->getPos();
  AI::EnemySkills toad;
  toad.begin( 141, 216, 26, 3749168, 14 );
  if( toad.ready( 100, 100, 3 ) || toad.ready( 350, 100, 26 ) )
    return false;
  auto tongue = toad.ready( 600, 100, 8 );
  if( !tongue || tongue->id != 347 || !tongue->effects.drawIn )
    return false;
  toad.recordCast( *tongue, 600 );
  if( toad.ready( 3000, 100, 8 ) )
    return false;

  const auto oldPos = pHostile->getPos();
  const auto ownerPos = pOwner->getPos();
  const auto away = oldPos + Common::Vector3{ 8.f, 0.f, 0.f };
  pHostile->setPos( away, false );
  for( auto victim : { pOwner, pDefender } )
  {
    Action::Action pull( pHostile, tongue->id, 0 );
    pull.setTargetId( victim->getId() );
    const auto hp = victim->getHp();
    if( !pull.init( 0, &tongue->effects ) )
      return false;
    pull.buildActionResults();
    const auto distance = Common::Util::distance( away, victim->getPos() );
    if( distance > pHostile->getRadius() + victim->getRadius() + 1.5f || distance < 0.1f || hp != victim->getHp() )
    {
      Logger::error( "Sticky Tongue failed for {}, distance {}", victim->getId(), distance );
      return false;
    }
  }
  pHostile->setPos( oldPos, false );
  pOwner->setPos( ownerPos, false );
  OfflineParty::displace( *pDefender, tankPosition );
  Logger::info( "Sticky Tongue range, cooldown, player and companion pull passed" );

  AI::EnemySkills imp;
  imp.begin( 148, 21, 21, 1135645, 9 );
  auto blizzard = imp.ready( 100, 100, 8 );
  if( !blizzard || blizzard->id != 967 )
    return false;
  imp.recordCast( *blizzard, 100 );
  auto spikes = imp.ready( 3100, 100, 2 );
  if( !spikes || spikes->id != 312 || !spikes->self || spikes->castMs != 1500 )
    return false;
  Action::Action shield( pHostile, spikes->id, 0 );
  shield.setTargetId( pHostile->getId() );
  if( !shield.init( 0, &spikes->effects ) )
    return false;
  shield.buildActionResults();
  resolveHits();
  if( !pHostile->hasStatusEffect( 198 ) )
  {
    Logger::error( "Ice Spikes did not grant the caster status" );
    return false;
  }
  auto hit = [&]( Entity::PlayerPtr attacker, uint32_t id, uint32_t amount ) {
    auto source = attacker->getAsChara();
    auto target = pHostile->getAsChara();
    const auto hp = attacker->getHp();
    Action::ActionResultBuilder builder( source, id, 1.f, 0, 0 );
    builder.damage( source, target, amount, Common::TypeDamageHp );
    builder.sendActionResults( { target } );
    resolveHits();
    return hp - attacker->getHp();
  };
  const auto before = pDefender->getHp();
  if( hit( pOwner, 8, 10 ) || hit( pOwner, 141, 10 ) || hit( pDefender, 9, 0 ) ||
      !hit( pDefender, 9, 10 ) || !hit( pOwner, 7, 10 ) )
  {
    Logger::error( "Ice Spikes failed to distinguish melee contact from other attacks" );
    return false;
  }
  pHostile->removeSingleStatusEffectById( 198 );
  if( hit( pDefender, 9, 10 ) )
    return false;
  pDefender->setHp( before );
  Logger::info( "Ice Spikes melee retaliation for player and companion passed" );

  AI::EnemySkills sylph;
  sylph.begin( 152, 65, 763, 1136225, 43 );
  if( sylph.ready( 100, 100, 12 ) )
    return false;
  const auto thunder = sylph.ready( 1100, 100, 12 );
  if( !thunder || thunder->id != 968 )
    return false;
  sylph.recordCast( *thunder, 1100 );
  if( sylph.ready( 4100, 100, 12 ) )
    return false;
  const auto cure = sylph.ready( 4350, 40, 12 );
  if( !cure || cure->id != 120 || !cure->self )
    return false;
  Action::Action heal( pHostile, cure->id, 0 );
  heal.setTargetId( pHostile->getId() );
  if( !heal.init( 0, &cure->effects ) )
    return false;
  const auto oldHp = pHostile->getHp();
  pHostile->setHp( 500 );
  heal.buildActionResults();
  resolveHits();
  Common::Service< Manager::TaskMgr >::ref().update( Common::Util::getTimeMs() + 1100 );
  if( pHostile->getHp() <= 500 )
  {
    Logger::error( "Sylvan Sigh failed to heal itself with Cure" );
    return false;
  }
  pHostile->setHp( oldHp );
  const auto shock = sylph.ready( 4600, 100, 12 );
  if( !shock || shock->id != 313 || !shock->self )
    return false;
  Action::Action reflect( pHostile, shock->id, 0 );
  reflect.setTargetId( pHostile->getId() );
  if( !reflect.init( 0, &shock->effects ) )
    return false;
  reflect.buildActionResults();
  resolveHits();
  if( !pHostile->hasStatusEffect( 199 ) || hit( pOwner, 8, 10 ) || !hit( pDefender, 9, 10 ) )
    return false;
  pHostile->removeSingleStatusEffectById( 199 );
  pDefender->removeSingleStatusEffectById( 2 );
  pDefender->setHp( before );
  Logger::info( "Sylvan Sigh ranged casting, self-heal and Shock Spikes passed" );

  AI::EnemySkills cactus;
  cactus.begin( 140, 287, 175, 3926526, 3 );
  if( cactus.ready( 100, 100, 1 ) )
    return false;
  auto needles = cactus.ready( 9100, 100, 1 );
  if( !needles || needles->id != 502 )
    return false;
  Action::Action burst( pHostile, needles->id, 0 );
  burst.setTargetId( pHostile->getId() );
  std::vector< Entity::CharaPtr > targets;
  if( !burst.init( 0, &needles->effects ) || !burst.snapshotAffectedActors( targets ) || targets.size() < 2 )
    return false;
  // Earlier attacks can leave a party member below their share of damage.
  // Start at full HP so the zero-HP floor cannot mask the exact split.
  for( const auto& target : targets )
    target->resetHp();
  burst.buildActionResults();
  resolveHits();
  const auto share = 100 / targets.size();
  for( size_t i = 0; i < targets.size(); ++i )
  {
    if( targets[ i ]->getMaxHp() - targets[ i ]->getHp() != share )
    {
      Logger::error( "100 Needles expected {} damage for {} of {} targets, HP {} -> {}", share,
                     targets[ i ]->getId(), targets.size(), targets[ i ]->getMaxHp(), targets[ i ]->getHp() );
      return false;
    }
  }
  pDefender->setHp( before );
  Logger::info( "100 Needles split damage across {} targets", targets.size() );
  return true;
}

static bool testGameFrameStream()
{
  using namespace Sapphire::Network::Packets;
  auto frame = []( uint8_t tag ) {
    FFXIVARR_PACKET_HEADER header{};
    FFXIVARR_PACKET_SEGMENT_HEADER part{};
    part.size = sizeof( part ) + 1;
    header.size = sizeof( header ) + part.size;
    header.count = 1;
    std::vector< uint8_t > bytes( header.size );
    std::memcpy( bytes.data(), &header, sizeof( header ) );
    std::memcpy( bytes.data() + sizeof( header ), &part, sizeof( part ) );
    bytes.back() = tag;
    return bytes;
  };
  auto first = frame( 1 ), second = frame( 2 ), third = frame( 3 );
  std::vector< uint8_t > stream, seen;
  auto receive = [ & ]( const auto&, const auto& packets ) {
    for( const auto& packet : packets )
      seen.push_back( packet.data.at( 0 ) );
  };
  for( size_t split = 0; split < third.size(); ++split )
  {
    seen.clear();
    stream = first;
    stream.insert( stream.end(), second.begin(), second.end() );
    stream.insert( stream.end(), third.begin(), third.begin() + split );
    if( consumeFrames( stream, receive ) != ( split ? Incomplete : Success ) ||
        seen != std::vector< uint8_t >{ 1, 2 } || stream.size() != split )
      return false;
    stream.insert( stream.end(), third.begin() + split, third.end() );
    if( consumeFrames( stream, receive ) != Success || !stream.empty() || seen != std::vector< uint8_t >{ 1, 2, 3 } )
      return false;
  }
  seen.clear();
  for( unsigned i = 0; i < 128; ++i )
  {
    auto bytes = frame( static_cast< uint8_t >( i ) );
    stream.insert( stream.end(), bytes.begin(), bytes.end() );
  }
  if( consumeFrames( stream, receive ) != Success || seen.size() != 128 || !stream.empty() )
    return false;
  for( size_t i = 0; i < seen.size(); ++i )
    if( seen[ i ] != i )
      return false;
  stream.resize( sizeof( FFXIVARR_PACKET_HEADER ) );
  if( consumeFrames( stream, receive ) != Malformed || seen.size() != 128 )
    return false;
  // A segment cannot borrow its last byte from the next frame.
  stream = first;
  stream.pop_back();
  FFXIVARR_PACKET_HEADER shortFrame{};
  shortFrame.size = static_cast< uint32_t >( stream.size() );
  shortFrame.count = 1;
  std::memcpy( stream.data(), &shortFrame, sizeof( shortFrame ) );
  if( consumeFrames( stream, receive ) != Malformed || seen.size() != 128 )
    return false;
  stream.insert( stream.end(), second.begin(), second.end() );
  if( consumeFrames( stream, receive ) != Malformed || seen.size() != 128 )
    return false;
  Logger::info( "World receive drained 128 frames in order and preserved all partial frame splits" );
  return true;
}

bool OfflinePartyTest::run( const Common::Vector3& start )
{
  const bool qarnHard = std::getenv( "XIV_QARN_HARD_TEST_ONLY" ) != nullptr;
  const bool castrum = std::getenv( "XIV_CASTRUM_TEST_ONLY" ) != nullptr;
  if( castrum || qarnHard || std::getenv( "XIV_SASTASHA_HARD_TEST_ONLY" ) )
  {
    const auto original = partyFolder;
    partyFolder = "../../../build/dungeon-party-test-" + std::to_string( Common::Util::getTimeMs() ) + "/";
    fs::create_directories( partyFolder );
    bool passed = true;
    const unsigned duty = castrum ? 15 : qarnHard ? 26 : 28;
    const unsigned firstSeed = castrum ? 16901 : qarnHard ? 36701 : 38701;
    for( unsigned seed = firstSeed; seed < firstSeed + 3 && passed; ++seed )
    {
      Common::Service< Common::Random::RNGMgr >::ref().getRNGEngine()->seed( seed );
      Logger::info( "Testing duty {} party seed {}", duty, seed );
      passed = testLightParty( duty );
    }
    partyFolder = original;
    return passed;
  }
  if( !testGameFrameStream() )
    return false;
  auto& exd = Common::Service< Data::ExdData >::ref();
  auto& partyMgr = Common::Service< Manager::PartyMgr >::ref();
  if( !testCompanionMovement() )
    return false;
  // The launcher supplies distinct rates to catch swapped or missing settings.
  auto rules = OfflineRules::get();
  if( OfflineRules::scale( 100, rules.questExp ) != 175 || OfflineRules::scale( 12, rules.explorationExp ) != 15 ||
      OfflineRules::scale( 100, rules.huntingLogExp ) != 300 || rules.monsterExp != 250 ||
      rules.craftingExp != 200 || rules.gatheringExp != 50 ||
      rules.fateExp != 50 || rules.fateGil != 125 || rules.fateSeals != 150 ||
      rules.leveExp != 80 || rules.leveGil != 120 || rules.visitors.townLimit != 6 || rules.visitors.fieldLimit != 2 ||
      rules.visitors.quests || !rules.visitors.duties || rules.visitors.combat || rules.visitors.pairedHunts ||
      rules.visitors.fates || rules.visitors.growth || !rules.visitors.greetings || rules.visitors.greetingSeconds != 180 ||
      OfflineRules::scale( 80, rules.questGil ) != 180 || rules.monsterGil != 23 || rules.lootRolls != 2 )
    return false;
  if( OfflineRules::scale( 100, 0 ) ||
      OfflineRules::scale( UINT32_MAX, 2000 ) != UINT32_MAX )
    return false;
  Logger::info( "Offline reward rates and limits passed" );

  // Exercise the real world managers without creating a character in the save.
  struct TestEnemy : Entity::BNpc {
    explicit TestEnemy( uint8_t level = 1 ) : m_testLevel( level )
    {
      m_radius = 0.5f;
      setClass( Common::ClassJob::Gladiator );
      m_status = Common::ActorStatus::Idle;
      m_invincibilityType = Common::InvincibilityNone;
      m_maxHp = 1000;
      m_hp = m_maxHp;
    }

    uint8_t getLevel() const override { return m_testLevel; }
    void spawn( Entity::PlayerPtr ) override {}
    uint8_t m_testLevel;
  };

  const auto original = partyFolder;
  partyFolder = "../../../build/party-test-" + std::to_string( Common::Util::getTimeMs() ) + "/";
  fs::create_directories( partyFolder );
  PartyLimitBreak gauge;
  gauge.members = { 1, 2, 3, 4 };
  gauge.update( 0, true, false, false );
  gauge.update( 2999, true, false, false );
  if( gauge.bars != 1 || gauge.amount || !gauge.update( 3000, true, false, false ) || gauge.amount != 75 )
    return false;
  gauge.update( 6000, false, false, false );
  gauge.update( 9000, true, true, false );
  if( gauge.bars != 2 || gauge.amount != 75 || !gauge.update( 12000, true, true, false ) || gauge.amount != 255 )
    return false;
  gauge.update( 420000, true, true, false );
  if( gauge.amount != 20000 || !gauge.update( 420001, false, false, false ) || gauge.amount != 10000 )
    return false;
  gauge.members.insert( { 5, 6, 7, 8 } );
  gauge.update( 420002, true, true, false );
  if( gauge.bars != 3 || !gauge.reserve( 1, 0 ) || gauge.release( 1, 1, true ) )
    return false;
  gauge.update( 420003, false, false, true );
  if( gauge.amount || gauge.caster )
    return false;
  if( !std::getenv( "XIV_FC_TEST_ONLY" ) && !std::getenv( "XIV_ACTION_TEST_ONLY" ) )
  {
    if( !testLightParty( 20002, true ) || !testLightParty( 20005, true ) )
      return false;
    // Recheck the gaol releases and healer positioning that previously caused losses.
    for( const auto seed : { 16956u, 16963u, 17015u } )
    {
      Common::Service< Common::Random::RNGMgr >::ref().getRNGEngine()->seed( seed );
      if( !testLightParty( 20002 ) )
      {
        Logger::error( "Titan party regression failed for seed {}", seed );
        return false;
      }
    }
    for( unsigned seed = 200010; seed < 200015; ++seed )
    {
      Common::Service< Common::Random::RNGMgr >::ref().getRNGEngine()->seed( seed );
      if( !testLightParty( 20001 ) )
        return false;
    }
    for( unsigned seed = 16901; seed <= 16903; ++seed )
    {
      Common::Service< Common::Random::RNGMgr >::ref().getRNGEngine()->seed( seed );
      if( !testLightParty( 20002 ) || !testLightParty( 9 ) || !testLightParty( 20003 ) )
        return false;
      Common::Service< Common::Random::RNGMgr >::ref().getRNGEngine()->seed( seed );
      if( !testLightParty( 1 ) || !testLightParty( 6 ) || !testLightParty( 8 ) || !testLightParty( 12 ) ||
          !testLightParty( 11 ) || !testLightParty( 13 ) || !testLightParty( 5 ) || !testLightParty( 20007 ) )
        return false;
    }
    if( !testLightParty( 20001, false, true ) )
      return false;
    if( !testAdventurerGear() )
    {
      Logger::error( "Visitor gear validation failed" );
      return false;
    }
    Common::Service< Common::Random::RNGMgr >::ref().getRNGEngine()->seed( 16901 );
    if( !testLightParty( 15 ) || !testLightParty( 16 ) )
    {
      Logger::error( "Castrum Meridianum or Praetorium party run failed" );
      return false;
    }
    Common::Service< Common::Random::RNGMgr >::ref().getRNGEngine()->seed( 16901 );
    if( !testLightParty( 10 ) )
    {
      Logger::error( "Wanderer's Palace party run failed" );
      return false;
    }
    Common::Service< Common::Random::RNGMgr >::ref().getRNGEngine()->seed( 16901 );
    if( !testLightParty( 14 ) )
    {
      Logger::error( "Amdapor Keep party run failed" );
      return false;
    }
    Common::Service< Common::Random::RNGMgr >::ref().getRNGEngine()->seed( 16901 );
    if( !testLightParty( 17 ) )
    {
      Logger::error( "Pharos Sirius party run failed" );
      return false;
    }
    Common::Service< Common::Random::RNGMgr >::ref().getRNGEngine()->seed( 18001 );
    if( !testLightParty( 18 ) || !testLightParty( 19 ) || !testLightParty( 20 ) || !testLightParty( 21 ) || !testLightParty( 22 ) || !testLightParty( 23 ) || !testLightParty( 24 ) || !testLightParty( 25 ) || !testLightParty( 27 ) )
    {
      Logger::error( "Copperbell Mines (Hard) party run failed" );
      return false;
    }
  }

  auto pOwner = Entity::make_Player();
  auto& playerMgr = Common::Service< Manager::PlayerMgr >::ref();
  pOwner->setId( FIRST_COMPANION_ID - 1 );
  if( playerMgr.findPlayer( pOwner->getId() ) )
    return false;
  pOwner->m_characterId = 123;
  pOwner->setClassJob( Common::ClassJob::Gladiator );
  pOwner->setLevel( 20 );
  pOwner->m_maxHp = 100;
  pOwner->m_hp = 100;
  pOwner->m_maxMp = 100;
  pOwner->m_mp = 100;
  pOwner->m_tp = 1000;
  pOwner->setConnected( true );
  pOwner->setLoadingComplete( true );

  auto& territoryMgr = Common::Service< Manager::TerritoryMgr >::ref();
  auto pCity = territoryMgr.getTerritoryByTypeId( 132 );
  auto pZone = territoryMgr.getTerritoryByTypeId( 148 );
  if( !pCity || !pZone )
    return false;
  pOwner->setTerritoryId( pZone->getGuId() );
  pOwner->setTerritoryTypeId( pZone->getTerritoryTypeId() );
  pOwner->setPos( start, false );
  std::strcpy( pOwner->m_name, "Local Test" );
  static_assert( offsetof( FFXIVIpcInitZone, Flag ) == 0x11 );
  pOwner->setIsLogin( true );
  if( InitZonePacket( *pOwner, *pZone ).data().Flag != 1 )
    return false;
  pOwner->setIsLogin( false );
  if( InitZonePacket( *pOwner, *pCity ).data().Flag || InitZonePacket( *pOwner, *pZone ).data().Flag )
    return false;
  Logger::info( "Play Guide login and subsequent area-change flags passed" );

  {
    TestEnemy enemy;
    const auto& letters = pOwner->getActorIdToHateSlotMap();
    for( uint32_t i = 0; i < 27; ++i )
    {
      enemy.setId( 0x4fffff00 + i );
      pOwner->hateListAdd( enemy );
      pOwner->hateListAdd( enemy );
      if( letters.at( enemy.getId() ) != i )
        return false;
    }
    enemy.setId( 0x4fffff01 );
    pOwner->hateListRemove( enemy );
    enemy.setId( 0x4fffff1a );
    pOwner->hateListLetterUpdate( enemy );
    if( letters.at( enemy.getId() ) != 1 )
      return false;
    pOwner->resetEnemyLetters();
    for( uint32_t i = 0; i < 55; ++i )
    {
      enemy.setId( 0x4fffff00 + i );
      pOwner->hateListAdd( enemy );
      if( letters.at( enemy.getId() ) != i % 26 )
        return false;
      pOwner->hateListRemove( enemy );
    }
    pOwner->resetEnemyLetters();
    if( !letters.empty() )
      return false;
    Logger::info( "Enemy letters across pulls, overflow, reuse and transfer reset passed" );
  }
  {
    using Buddy = Entity::BattleBuddy;
    Buddy::Progress training;
    if( training.train( 0 ) || training.feed( 8166 ) || training.feed( 7799 ) ||
        !training.gain( 99 ) || training.rank || training.points() || !training.gain( 1 ) ||
        training.rank != 1 || training.exp || training.points() != 1 || !training.train( Buddy::Attack ) ||
        training.train( Buddy::Attack ) || training.train( 3 ) || training.train( UINT32_MAX ) )
      return false;
    if( !training.gain( 4000 + 38000 + 7 ) || training.rank != 3 || training.exp != 7 ||
        training.points() != 5 || !training.train( Buddy::Attack ) || !training.train( Buddy::Attack ) ||
        training.points() || training.train( Buddy::Healing ) )
      return false;
    if( !training.gain( UINT32_MAX ) || training.rank != 10 || training.exp || training.gain( 1 ) ||
        !training.feed( 7799 ) || training.points() != 55 || training.feed( 7799 ) )
      return false;
    for( unsigned i = 11; i <= 20; ++i )
    {
      const auto available = training.points();
      if( !training.feed( 8166 ) || training.feed( 8166 ) || training.cap != i ||
          !training.gain( UINT32_MAX ) || training.rank != i || training.exp ||
          training.points() != available + ( i <= 16 ? 10 : i - 6 ) )
        return false;
    }
    if( training.points() != 165 || training.feed( 8166 ) || training.gain( 1 ) )
      return false;
    for( unsigned line = 0; line < 3; ++line )
    {
      for( unsigned level = 1; level <= 10; ++level )
        if( !training.train( line ) || training.skills[ line ] != level )
          return false;
      if( training.train( line ) )
        return false;
    }
    if( training.points() )
      return false;
    Buddy loaded;
    loaded.restore( training );
    if( loaded.progress().rank != 20 || loaded.progress().skills != training.skills || loaded.progress().points() )
      return false;
    loaded.restore( { UINT32_MAX, 1, 0, { 255, 0, 0 } } );
    if( loaded.progress().cap != 10 || loaded.progress().points() != 1 || loaded.progress().exp != 3999 )
      return false;
    Logger::info( "Chocobo rank thresholds, skill points, training, reset and onion gates passed" );
    auto& buddy = pOwner->battleBuddy();
    if( buddy.summon( *pOwner ) )
      return false;
    pOwner->setRewardFlag( static_cast< Common::UnlockEntry >( 18 ) );
    pOwner->setTerritoryId( pCity->getGuId() );
    if( buddy.summon( *pOwner ) )
      return false;
    pOwner->setTerritoryId( pZone->getGuId() );
    if( !buddy.summon( *pOwner ) || buddy.summon( *pOwner ) || buddy.stance() != Entity::BattleBuddy::Free )
      return false;
    auto bird = pZone->getActiveBNpcByEntityId( buddy.actorId() );
    if( !bird || bird->getBuddyOwner() != pOwner || bird->getBNpcBaseId() != 952 || bird->getBNpcNameId() != 780 ||
        bird->getLevel() != pOwner->getEffectiveLevel() || pOwner->getPartyId() )
      return false;
    for( uint32_t command : { 3u, 5u, 6u, 7u, 4u } )
    {
      buddy.handleCommand( *pOwner, command );
      buddy.update( *pOwner, Common::Util::getTimeMs() );
      if( buddy.stance() != command || buddy.actorId() != bird->getId() )
        return false;
    }
    buddy.handleCommand( *pOwner, 258 );
    if( !buddy.active() )
      return false;
    auto preyInfo = std::make_shared< Common::BNpcCacheEntry >();
    preyInfo->BaseId = 32;
    preyInfo->NameId = 32;
    preyInfo->Level = pOwner->getLevel();
    preyInfo->x = bird->getPos().x + 1.f;
    preyInfo->y = bird->getPos().y;
    preyInfo->z = bird->getPos().z;
    auto prey = std::make_shared< Entity::BNpc >( 0x4ffffff8, preyInfo, *pZone, 10000, Common::Enemy );
    pZone->pushActor( prey );
    const auto tick = Common::Util::getTimeMs() + 1500;
    pOwner->setTargetId( prey->getId() );
    buddy.update( *pOwner, tick );
    if( bird->getTargetId() == prey->getId() )
      return false;
    prey->hateListAdd( pOwner, 1 );
    buddy.handleCommand( *pOwner, Entity::BattleBuddy::Follow );
    buddy.update( *pOwner, tick + 300 );
    if( bird->getTargetId() == prey->getId() )
      return false;
    buddy.handleCommand( *pOwner, Entity::BattleBuddy::Attacker );
    buddy.update( *pOwner, tick + 600 );
    resolveHits();
    Common::Service< Manager::TaskMgr >::ref().update( Common::Util::getTimeMs() + 2000 );
    if( bird->getTargetId() != prey->getId() || prey->getHp() >= 10000 )
    {
      Logger::error( "Buddy assist failed, target {}, enemy HP {}", bird->getTargetId(), prey->getHp() );
      return false;
    }
    const auto initialExp = pOwner->getCurrentExp();
    playerMgr.onMonsterKill( *pOwner, *prey, 0 );
    playerMgr.onMonsterKill( *pOwner, *prey, 292 );
    playerMgr.onMonsterKill( *pOwner, *prey, 292 );
    playerMgr.onMonsterKill( *pOwner, *prey, 292 );
    // The smoke fixture scales each kill to 250% before applying its chain bonus.
    constexpr uint32_t chainAward = 730 + 876 + 912;
    if( buddy.progress().rank != 1 || buddy.progress().exp != chainAward - 100 ||
        pOwner->getCurrentExp() != initialExp + chainAward )
    {
      Logger::error( "Shared EXP chain failed, player {}, buddy {}", pOwner->getCurrentExp(), buddy.progress().exp );
      return false;
    }
    pOwner->setCurrentExp( initialExp );
    pOwner->expChain() = {};
    const auto savedProgress = buddy.progress();
    pOwner->setLevel( 60 );
    pOwner->setLevelSync( 20 );
    playerMgr.onMonsterKill( *pOwner, *prey, 100 );
    playerMgr.onMonsterKill( *pOwner, *prey, 100 );
    if( pOwner->getCurrentExp() || buddy.progress().exp != savedProgress.exp + 250 + 300 )
    {
      Logger::error( "Synced capped owner failed to share chain with companion" );
      return false;
    }
    buddy.restore( savedProgress );
    pOwner->setLevelSync( 0 );
    pOwner->setLevel( 20 );
    pOwner->setCurrentExp( initialExp );
    pOwner->expChain() = {};
    Logger::info( "Shared player and chocobo EXP chain awards passed" );
    buddy.onKill( *pOwner, *prey, 4100 - chainAward );
    if( buddy.progress().rank != 2 || buddy.progress().exp || !buddy.train( *pOwner, Buddy::Attack ) ||
        !buddy.train( *pOwner, Buddy::Attack ) || buddy.train( *pOwner, Buddy::Defense ) )
      return false;
    buddy.onKill( *pOwner, *prey, UINT32_MAX );
    for( auto line : { Buddy::Attack, Buddy::Defense, Buddy::Healing } )
      while( buddy.progress().skills[ line ] < 4 )
        if( !buddy.train( *pOwner, line ) )
          return false;
    if( bird->getMaxHp() != pOwner->getMaxHp() * 120 / 100 )
      return false;
    auto useSkill = [&]( Buddy::Command command, uint64_t delay ) {
      buddy.handleCommand( *pOwner, command );
      buddy.update( *pOwner, tick + delay );
      auto action = bird->getCurrentAction();
      if( action )
      {
        action->execute();
        bird->setCurrentAction( nullptr );
      }
      resolveHits();
      Common::Service< Manager::TaskMgr >::ref().update( Common::Util::getTimeMs() + 2000 );
    };
    useSkill( Buddy::Attacker, 4000 );
    if( !prey->hasStatusEffect( 236 ) || prey->hasStatusEffect( 9 ) )
    {
      Logger::error( "Attacker stance failed to isolate Choco Beak" );
      return false;
    }
    useSkill( Buddy::Defender, 8000 );
    if( !prey->hasStatusEffect( 9 ) )
    {
      Logger::error( "Defender stance failed to apply Choco Kick" );
      return false;
    }
    bird->setHp( 20 );
    useSkill( Buddy::Follow, 12000 );
    if( bird->getHp() != 20 )
      return false;
    useSkill( Buddy::Healer, 16000 );
    if( bird->getHp() <= 20 || bird->getTargetId() == prey->getId() )
    {
      Logger::error( "Healer stance failed to use Choco Cure" );
      return false;
    }
    bird->setHp( bird->getMaxHp() * 8 / 10 );
    useSkill( Buddy::Free, 20000 );
    if( !bird->hasStatusEffect( 237 ) )
    {
      Logger::error( "Free stance failed to use Choco Regen" );
      return false;
    }
    buddy.restore( { 0, 20, 20, { 10, 10, 10 } } );
    prey->setTargetId( bird->getId() );
    useSkill( Buddy::Defender, 24000 );
    if( !bird->hasStatusEffect( 195 ) )
    {
      Logger::error( "Defender stance failed to use Choco Guard" );
      return false;
    }
    bird->setHp( bird->getMaxHp() * 8 / 10 );
    useSkill( Buddy::Healer, 28000 );
    if( !bird->hasStatusEffect( 238 ) )
    {
      Logger::error( "Healer stance failed to use Choco Surge" );
      return false;
    }
    pOwner->addInRangeActor( bird );
    bird->addInRangeActor( pOwner );
    pOwner->setHp( 60 );
    bird->setHp( 72 );
    useSkill( Buddy::Healer, 32000 );
    if( pOwner->getHp() <= 60 || bird->getHp() <= 72 )
    {
      Logger::error( "Choco Medica failed, owner HP {}, bird HP {}", pOwner->getHp(), bird->getHp() );
      return false;
    }
    pOwner->setHp( 100 );
    bird->removeInRangeActor( *pOwner );
    pOwner->removeInRangeActor( *bird );
    Logger::info( "Chocobo training, traits and stance abilities passed" );
    buddy.handleCommand( *pOwner, 2 );
    buddy.restore( {} );
    if( prey->hateListHasActor( bird ) )
      return false;
    prey->hateListClear();
    pZone->removeActor( prey );
    pOwner->setTargetId( Common::INVALID_GAME_OBJECT_ID64 );
    pOwner->resetEnemyLetters();
    buddy.handleCommand( *pOwner, 2 );
    buddy.handleCommand( *pOwner, 4 );
    if( buddy.active() || pZone->getActiveBNpcByEntityId( bird->getId() ) || !buddy.summon( *pOwner ) )
      return false;
    const auto second = buddy.actorId();
    buddy.leave( *pOwner, *pZone );
    if( buddy.active() || pZone->getActiveBNpcByEntityId( second ) )
      return false;
    const auto now = Common::Util::getTimeMs();
    buddy.update( *pOwner, now + 500 );
    if( !buddy.active() )
      return false;
    buddy.update( *pOwner, now + 1800001 );
    if( buddy.active() || buddy.stance() != Entity::BattleBuddy::Withdraw )
      return false;
    Logger::info( "Chocobo unlock, field summon, commands, withdrawal, transfer and expiry passed" );
  }

  {
    using Pet = Entity::SummonedPet;
    auto summoner = Entity::make_Player();
    summoner->setId( FIRST_COMPANION_ID - 2 );
    summoner->m_characterId = 127;
    std::strcpy( summoner->m_name, "Pet Tester" );
    summoner->initInventory();
    summoner->setLookAt( Common::CharaLook::Race, 1 );
    summoner->setLookAt( Common::CharaLook::Tribe, 1 );
    summoner->setTerritoryId( pZone->getGuId() );
    summoner->setTerritoryTypeId( pZone->getTerritoryTypeId() );
    summoner->setPos( start, false );
    summoner->setIsLogin( false );
    summoner->setTp( 1000 );
    summoner->setConnected( true );
    summoner->setLoadingComplete( true );
    auto& pets = summoner->summon();
    summoner->setClassJob( Common::ClassJob::Arcanist );
    summoner->setLevel( 60 );
    Tests::equipAdventurer( *summoner, { 2143 } ); // Leather Grimoire
    const auto fail = []( int line ) {
      Logger::error( "Summoned pet regression at line {}", line );
      return false;
    };
    const auto cast = [&]( uint16_t spell, uint64_t target = 0 ) {
      summoner->resetMp();
      Action::Action skill( summoner->getAsChara(), spell, 0 );
      skill.setTargetId( target ? target : summoner->getId() );
      const auto initialized = skill.init();
      if( !initialized || !skill.preCheck() || !skill.consumeResources() )
      {
        Logger::error( "Pet spell {} failed, init={}, HP={}, MP={}, level={}, target={}, pet check={}, self visible={}",
                       spell, initialized, summoner->getHp(), summoner->getMp(), summoner->getEffectiveLevel(),
                       !!skill.getTargetChara(), pets.canCast( *summoner, spell, skill.getTargetChara() ),
                       summoner->canResolveAction( *summoner ) );
        return false;
      }
      skill.buildActionResults();
      resolveHits();
      Common::Service< Manager::TaskMgr >::ref().update( Common::Util::getTimeMs() + 2000 );
      return true;
    };
    // At level 60 the NPC threat value is 215. Check the owner's 30% tier
    // on both damage and healing before any Rouse or Spur effects.
    const auto checkPetTraits = [&]( const Entity::BNpcPtr& actor ) {
      if( !actor || actor->getLevel() != 60 ) return false;
      const auto hit = Math::CalcStats::calcActionDamage( *actor, 1100, Common::BaseParam::Intelligence, 1.f, 0, false, false );
      const auto cure = Math::CalcStats::calcActionHealing( *actor, 1100, 1.f );
      const auto heal = cure.second == Common::TypeCriticalRecoverHp ?
                        cure.first / Math::CalcStats::criticalHitBonus( *actor ) : cure.first;
      constexpr float expected = 215.f * 2.25f * 10.f * 1.30f;
      return std::abs( hit.first - expected ) <= expected * 0.05f + 1.f &&
             std::abs( heal - expected ) <= expected * 0.05f + 1.f;
    };
    if( pets.canCast( *summoner, 171, summoner ) || !cast( 165 ) || pets.kind() != Pet::Emerald )
      return fail( __LINE__ );
    auto first = pets.actor( *summoner );
    if( !checkPetTraits( first ) ) return fail( __LINE__ );
    if( !first || Pet::identify( *first ) != Pet::Emerald || !pets.command( *summoner, Pet::Stay, 0 ) ||
        !pets.command( *summoner, Pet::Steady, 0 ) || pets.command( *summoner, Pet::Place, 0 ) ||
        pets.command( *summoner, 32, summoner->getId() ) || pets.command( *summoner, 637, summoner->getId() ) ||
        !cast( 170 ) || pets.kind() != Pet::Topaz || pZone->getActiveBNpcByEntityId( first->getId() ) )
      return fail( __LINE__ );
    auto pet = pets.actor( *summoner );
    summoner->addInRangeActor( pet );
    pet->addInRangeActor( summoner );
    if( !cast( 171 ) || !pet->hasStatusEffect( 184 ) || !cast( 176 ) || !pet->hasStatusEffect( 187 ) ||
        summoner->hasStatusEffect( 184 ) || summoner->hasStatusEffect( 187 ) )
      return fail( __LINE__ );
    pet->setHp( pet->getMaxHp() / 2 );
    const auto injured = pet->getHp();
    pet->getStatusEffectById( 184 )->onTick();
    if( pet->getHp() != injured + pet->getMaxHp() * 8 / 100 || pet->getHp() == injured )
      return fail( __LINE__ );
    pets.leave( *summoner, *pZone );
    pets.update( *summoner, Common::Util::getTimeMs() + 1000 );
    if( !pets.actor( *summoner ) || pet == pets.actor( *summoner ) || pets.kind() != Pet::Topaz )
      return fail( __LINE__ );
    summoner->setClassJob( Common::ClassJob::Summoner );
    if( pets.kind() || !cast( 180 ) || pets.kind() != Pet::Ifrit || pets.command( *summoner, 31, 0 ) )
      return fail( __LINE__ );
    summoner->updateQuestsCompleted( 1092 );
    summoner->updateQuestsCompleted( 1095 );
    if( !cast( 170 ) || pets.kind() != Pet::Titan || !cast( 165 ) || pets.kind() != Pet::Garuda )
      return fail( __LINE__ );
    pet = pets.actor( *summoner );
    if( !checkPetTraits( pet ) ) return fail( __LINE__ );
    summoner->addInRangeActor( pet );
    pet->addInRangeActor( summoner );
    auto info = std::make_shared< Common::BNpcCacheEntry >();
    info->BaseId = info->NameId = 32;
    info->Level = 60;
    info->x = pet->getPos().x + 1.f;
    info->y = pet->getPos().y;
    info->z = pet->getPos().z;
    auto dummy = std::make_shared< Entity::BNpc >( pZone->getNextActorId(), info, *pZone, 10000, Common::Enemy );
    pZone->pushActor( dummy );
    summoner->addInRangeActor( dummy );
    dummy->addInRangeActor( summoner );
    pet->addInRangeActor( dummy );
    dummy->addInRangeActor( pet );
    if( !cast( 183 ) || !pet->hasStatusEffect( 192 ) || !pets.command( *summoner, Pet::Obey, dummy->getId() ) ||
        !cast( 184, dummy->getId() ) || pets.canCast( *summoner, 184, dummy ) )
      return fail( __LINE__ );
    pets.update( *summoner, Common::Util::getTimeMs() + 1000 );
    resolveHits();
    Common::Service< Manager::TaskMgr >::ref().update( Common::Util::getTimeMs() + 2000 );
    if( dummy->getHp() >= 10000 || !dummy->hateListHasActor( pet ) || !dummy->hateListHasActor( summoner ) )
      return fail( __LINE__ );
    if( !pets.command( *summoner, Pet::Away, 0 ) || pets.actor( *summoner ) || dummy->hateListHasActor( pet ) )
      return fail( __LINE__ );
    for( const auto spell : { 170, 180 } )
    {
      if( !cast( spell ) ) return fail( __LINE__ );
      pet = pets.actor( *summoner );
      pet->addInRangeActor( dummy );
      dummy->addInRangeActor( pet );
      const auto hp = dummy->getHp();
      if( !cast( 184, dummy->getId() ) ) return fail( __LINE__ );
      pets.update( *summoner, Common::Util::getTimeMs() + 1000 );
      resolveHits();
      Common::Service< Manager::TaskMgr >::ref().update( Common::Util::getTimeMs() + 2000 );
      if( dummy->getHp() >= hp ) return fail( __LINE__ );
      if( spell == 170 && ( !pet->getAreaObject() || !pet->hasStatusEffect( 312 ) || dummy->hasStatusEffect( 312 ) ) )
        return fail( __LINE__ );
      if( spell == 180 && !dummy->hasStatusEffect( 314 ) ) return fail( __LINE__ );
      pets.dismiss( *summoner );
      if( pet->getAreaObject() ) return fail( __LINE__ );
    }
    dummy->hateListClear();
    pZone->removeActor( dummy );
    summoner->resetEnemyLetters();
    summoner->removeQuestsCompleted( 1092 );
    summoner->removeQuestsCompleted( 1095 );
    summoner->setClassJob( Common::ClassJob::Scholar );
    if( !cast( 165 ) || pets.kind() != Pet::Eos || !pets.command( *summoner, Pet::Obey, 0 ) ||
        !pets.command( *summoner, 802, summoner->getId() ) )
      return fail( __LINE__ );
    pet = pets.actor( *summoner );
    if( !checkPetTraits( pet ) ) return fail( __LINE__ );
    Logger::info( "Maim and Mend on Carbuncle, Garuda and Eos passed" );
    summoner->addInRangeActor( pet );
    pet->addInRangeActor( summoner );
    summoner->setHp( 20 );
    pets.update( *summoner, Common::Util::getTimeMs() + 1000 );
    if( auto action = pet->getCurrentAction() )
    {
      action->execute();
      pet->setCurrentAction( nullptr );
    }
    resolveHits();
    Common::Service< Manager::TaskMgr >::ref().update( Common::Util::getTimeMs() + 2000 );
    if( summoner->getHp() <= 20 || !cast( 170 ) || pets.kind() != Pet::Selene )
      return fail( __LINE__ );
    if( !cast( 3587 ) || pets.kind() || !summoner->hasStatusEffect( 791 ) || !summoner->hasStatusEffect( 304 ) ||
        pets.canCast( *summoner, 165, summoner ) )
      return fail( __LINE__ );
    summoner->removeSingleStatusEffectById( 791 );
    Logger::info( "Summoned pet lifecycle, orders, support skills, fairy healing and Dissipation passed" );
    summoner->setClassJob( Common::ClassJob::Machinist );
    summoner->setLevel( 60 );
    summoner->calculateStats();
    summoner->resetMp();
    auto turretDummy = std::make_shared< Entity::BNpc >( pZone->getNextActorId(), info, *pZone, 10000, Common::Enemy );
    pZone->pushActor( turretDummy );
    summoner->addInRangeActor( turretDummy );
    turretDummy->addInRangeActor( summoner );
    for( auto id : { 2864, 2865 } )
    {
      Action::Action place( summoner->getAsChara(), id, 0 );
      place.setPos( start );
      if( !place.init() || !place.preCheck() ) return fail( __LINE__ );
      place.buildActionResults();
      pet = pets.actor( *summoner );
      if( !pet || Pet::identify( *pet ) != ( id == 2864 ? Pet::Rook : Pet::Bishop ) ||
          !pet->hasFlag( Entity::Immobile ) || pets.command( *summoner, Pet::Heel, 0 ) ) return fail( __LINE__ );
      summoner->addInRangeActor( pet );
      pet->addInRangeActor( summoner );
      if( !cast( 2885 ) || !pet->hasStatusEffect( 688 ) || !cast( 2889 ) || !pet->hasStatusEffect( 852 ) )
        return fail( __LINE__ );
      summoner->setTp( 500 );
      const auto before = summoner->getMp();
      pets.update( *summoner, Common::Util::getTimeMs() + 3100 );
      if( ( id == 2864 && ( summoner->getTp() != 560 || summoner->getMp() >= before ) ) ||
          !cast( 2889 ) || pet->hasStatusEffect( 852 ) ) return fail( __LINE__ );
      pet->addInRangeActor( turretDummy );
      turretDummy->addInRangeActor( pet );
      pets.aim( turretDummy->getId() );
      const auto hpBefore = turretDummy->getHp();
      pets.update( *summoner, Common::Util::getTimeMs() + 6300 );
      resolveHits();
      Common::Service< Manager::TaskMgr >::ref().update( Common::Util::getTimeMs() + 2000 );
      if( turretDummy->getHp() >= hpBefore || !turretDummy->hasStatusEffect( id == 2864 ? 493 : 494 ) )
        return fail( __LINE__ );
    }
    if( !cast( 3487 ) || pets.kind() || pets.actor( *summoner ) ) return fail( __LINE__ );
    turretDummy->hateListClear();
    pZone->removeActor( turretDummy );
    Logger::info( "Rook and Bishop deployment, Promotion, Hypercharge and retrieval passed" );
  }

  {
    using namespace Sapphire::Network::Packets;
    Network::GameConnection connection( std::make_shared< Network::Hive >(), nullptr );
    FFXIVARR_PACKET_RAW packet{};
    const auto header = sizeof( FFXIVARR_IPC_HEADER );
    packet.data.resize( header + 40 );
    packet.data[ 2 ] = 0x78;
    packet.data[ 3 ] = 0x02;
    const float directions[] = { 0.75f, 1.25f, -1.5f };
    const float positions[] = { start.x + 1.f, start.y, start.z, start.x + 5.f, start.y, start.z };
    std::memcpy( packet.data.data() + header, directions, sizeof( directions ) );
    std::memcpy( packet.data.data() + header + 16, positions, sizeof( positions ) );
    connection.moveHandler( packet, *pOwner );
    if( pOwner->getPos().x != positions[ 0 ] || pOwner->getPos().z != start.z || pOwner->getRot() != directions[ 0 ] )
      return false;
    packet.data.resize( header + 24 );
    std::memcpy( packet.data.data() + header + 12, positions + 3, 12 );
    connection.moveHandler( packet, *pOwner );
    if( pOwner->getPos().x != positions[ 0 ] )
      return false;
    packet.data[ 2 ] = 0x9a;
    packet.data[ 3 ] = 1;
    connection.moveHandler( packet, *pOwner );
    if( pOwner->getPos().x != positions[ 3 ] || pOwner->getPos().z != start.z )
      return false;
    const float invalid = std::numeric_limits< float >::quiet_NaN();
    std::memcpy( packet.data.data() + header + 12, &invalid, sizeof( invalid ) );
    connection.moveHandler( packet, *pOwner );
    if( pOwner->getPos().x != positions[ 3 ] )
      return false;
    pOwner->setPos( start, false );
    pOwner->setRot( 0 );
    Logger::info( "Instance and field movement, prediction, short packets and NaN checks passed" );
  }

  playerMgr.m_playerMapById[ pOwner->getId() ] = pOwner;
  if( !testPlayerConditions( *pOwner ) )
    return false;
  const auto local = AdventurerTasks::load( 148, {} );
  Logger::info( "Central Shroud visitor tasks: {} stops and {} local quests", local.stops.size(), local.quests.size() );
  if( local.stops.empty() || local.quests.empty() )
    return false;

  // Loam Maintenance follows both branches at Summerford Farms.
  AdventurerTasks::Area farms;
  farms.quests = { { 66000 }, { 66002 }, { 66003 } };
  auto pVisitor = Entity::make_Player();
  pVisitor->setClassJob( Common::ClassJob::Marauder );
  pVisitor->setLevel( 15 );
  if( farms.canAccept( 66003, *pVisitor, { 66000 } ) || farms.canAccept( 66003, *pVisitor, { 66002 } ) ||
      !farms.canAccept( 66003, *pVisitor, { 66000, 66002 } ) ||
      farms.canAccept( 66003, *pVisitor, { 66000, 66002, 66003 } ) )
    return false;

  pVisitor->setLevel( 1 );
  if( farms.canAccept( 66003, *pVisitor, { 66000, 66002 } ) )
    return false;

  auto peaceful = rules.visitors;
  peaceful.quests = true;
  peaceful.duties = false;
  const auto routes = AdventurerTasks::load( 148, peaceful );
  if( routes.stops.size() != local.stops.size() || routes.quests.empty() || !routes.duties.empty() )
    return false;
  for( const auto& route : routes.quests )
  {
    for( const auto& step : route.steps )
    {
      if( step.activity == AdventurerTasks::Activity::Hunt )
        return false;
    }
  }
  if( !AdventurerTasks::load( 148, rules.visitors ).quests.empty() )
    return false;
  Logger::info( "Visitor activity filters passed with {} non-combat quest routes", routes.quests.size() );

  LivingWorld::simulate( *pOwner, 1000, { 7, 0, false } );
  if( LivingWorld::visitor( *pOwner, 0 ) )
    return false;

  LivingWorld::logout( *pOwner );
  {
    using namespace AdventurerLife;
    Journal legacy;
    std::ostringstream data;
    for( size_t i = 0; i < originalSize; ++i )
      data << i << '\n';
    data << "63 66003\n3 0\n";
    std::istringstream input( data.str() );
    legacy.read( input );
    legacy.memory[ 255 ] = { 132, 64, 4, 0, 1000, 0 };
    legacy.advance( 255, 1001, false );
    if( legacy.memory[ 255 ].zone != 133 || legacy.journeys[ 255 ] )
      return false;
    legacy.advance( 255, 5000, true );
    Journal restored;
    std::istringstream saved( legacy.write() );
    restored.read( saved );
    if( !restored.completed[ 63 ].count( 66003 ) || restored.journeys[ 63 ] != 63 ||
        !restored.journeys[ 255 ] || restored.memory[ 255 ].goodwill != 4 ||
        restored.memory[ 255 ].friendSlot != 64 || restored.recent != legacy.recent ||
        jobFor( 4, 29 ) != 4 || jobFor( 4, 30 ) != 22 )
      return false;
    std::set< std::string > names;
    for( size_t i = originalSize; i < rosterSize; ++i )
    {
      auto identity = extraProfile( i );
      personalize( identity, i );
      if( !OfflineRoster::validName( identity.name ) || !names.insert( identity.name ).second ||
          !isCombat( identity.job ) || !identity.awake( identity.shift ) || identity.awake( ( identity.shift + 18 ) % 24 ) )
        return false;
    }
    std::set< uint32_t > story;
    VisitorRules storyRules;
    storyRules.quests = false;
    if( AdventurerTasks::advanceStory( 0, 50, storyRules, story ) )
      return false;
    storyRules.quests = true;
    for( size_t step = 0; step < 400 && AdventurerTasks::advanceStory( 0, 50, storyRules, story ); ++step )
      if( story.size() != step + 1 )
        return false;
    Logger::info( "Visitor journal migration, roster, schedules and background travel passed, {} story quests", story.size() );
    if( !story.count( 66060 ) || !story.count( 66049 ) || !story.count( 66213 ) )
      return false;
  }
  // Exercise an actual visitor cast, including the action target lookup and delayed effect.
  {
    VisitorRules helperRules{ 0, 1, false };
    const auto origin = pOwner->getPos();
    LivingWorld::simulate( *pOwner, 900, helperRules );
    auto medic = LivingWorld::visitor( *pOwner, 0 );
    if( !medic )
      return false;
    medic->setClassJob( Common::ClassJob::Whitemage );
    medic->setLevel( 35 );
    CompanionGear gear;
    refreshStats( *medic, gear );
    pOwner->Chara::setPos( medic->getPos(), false );
    pOwner->setHp( 5 );
    LivingWorld::simulate( *pOwner, 1000, helperRules );
    auto cure = medic->getCurrentAction();
    if( !cure || cure->getId() != 120 || cure->getTargetId() != pOwner->getId() )
    {
      Logger::error( "Visitor failed to start Cure on a wounded player" );
      return false;
    }
    cure->execute();
    medic->setCurrentAction( nullptr );
    auto& tasks = Common::Service< Manager::TaskMgr >::ref();
    tasks.update( Common::Util::getTimeMs() );
    tasks.update( Common::Util::getTimeMs() + 501 );
    if( pOwner->getHp() <= 5 )
    {
      Logger::error( "Visitor Cure did not resolve" );
      return false;
    }
    pOwner->resetHp();
    medic->setHp( 0 );
    medic->setStatus( Common::ActorStatus::Dead );
    LivingWorld::simulate( *pOwner, 1100, helperRules );
    pOwner->setTargetId( medic->getId() );
    if( pOwner->lookupTargetById( medic->getId(), true ) != medic )
      return false;
    medic->addStatusEffectById( Sapphire::StatusEffect::make_StatusEffect(
        Action::Resurrection::PendingRaise, pOwner, medic, 60000, 3000 ) );
    LivingWorld::simulate( *pOwner, 1200, helperRules );
    if( !medic->isAlive() || !medic->hasStatusEffect( Action::Resurrection::Weakness ) )
      return false;
    pOwner->setTargetId( Common::INVALID_GAME_OBJECT_ID64 );
    pOwner->Chara::setPos( origin, false );
    LivingWorld::logout( *pOwner );
    Logger::info( "Visitor Cure, player targeting and resurrection acceptance passed" );
  }
  persist( partyFolder + "123.journeys", "11" );
  LivingWorld::simulate( *pOwner, 1000, { 0, 3, true } );
  auto pScout = LivingWorld::visitor( *pOwner, 0 );
  auto pOther = LivingWorld::visitor( *pOwner, 2 );
  if( !pScout || !pOther || LivingWorld::visitor( *pOwner, 3 ) || pScout->getName() == pOther->getName() ||
      pScout->getPartyId() || playerMgr.findPlayer( pScout->getId() ) || pOwner->getPartyId() )
  {
    Logger::error( "Visitor population failed at {}, {}, {}", start.x, start.y, start.z );
    return false;
  }
  auto inspected = LivingWorld::inspect( *pOwner, pScout->getId() );
  if( LivingWorld::findByCharacterId( *pOwner, pScout->getCharacterId() ) != pScout ||
      LivingWorld::findByCharacterId( *pOther, pScout->getCharacterId() ) ||
      LivingWorld::findByCharacterId( *pOwner, pScout->getCharacterId() ^ ( 1ull << 40 ) ) ||
      LivingWorld::findByCharacterId( *pOwner, 0 ) )
    return false;
  if( inspected != pScout || LivingWorld::inspect( *pOther, pScout->getId() ) )
    return false;
  if( !AdventurerLife::testCompanySocial() || !testCompanies() )
    return false;
  for( size_t i = 0; i < 3; ++i )
  {
    auto actor = LivingWorld::visitor( *pOwner, i );
    if( !actor || !validateCompanyProfile( *pOwner, actor, static_cast< uint16_t >( actor->getId() - 0x1ffe0000u + 1 ) ) ||
        makeCompanyProfile( *pOther, actor->getId(), 0 )->data().FreeCompanyID )
      return false;
  }
  InspectPacket examination( *pOwner, inspected );
  const auto& info = examination.data();
  if( !info.Equipment[ Common::MainHand ].CatalogId || info.Name != pScout->getName() ||
      info.MainWeaponModelId != pScout->getModelMainWeapon() )
    return false;
  for( uint16_t slot = 0; slot <= Common::SoulCrystal; ++slot )
  {
    auto item = pScout->getItemAt( Common::GearSet0, slot );
    const auto& entry = info.Equipment[ slot ];
    if( entry.CatalogId != ( item ? item->getId() : 0 ) )
      return false;
    if( !item )
      continue;
    if( entry.Pattern != item->getPattern() || entry.Stain != item->getStain() || entry.HQ != item->isHq() )
      return false;
    for( size_t j = 0; j < item->materia.size(); ++j )
      if( entry.Materia[ j ].Type != item->materia[ j ].type || entry.Materia[ j ].Grade != item->materia[ j ].grade )
        return false;
  }
  Logger::info( "Visitor Examine matched gear, persistent company profiles and personal ranks" );
  // The 3.3 client suppresses Online on nameplates, but displays Offline as an icon.
  static_assert( offsetof( FFXIVIpcPlayerSpawn, OnlineStatus ) == 0x7C );
  const auto online = static_cast< uint8_t >( Common::OnlineStatus::Online );
  if( !pScout->isConnected() || PlayerSpawnPacket( *pScout, *pOwner ).data().OnlineStatus != online ||
      PlayerSpawnPacket( *pOwner, *pScout ).data().OnlineStatus != online )
  {
    Logger::error( "Incorrect non-party player or visitor nameplate status" );
    return false;
  }
  const auto offline = 1ULL << static_cast< uint8_t >( Common::OnlineStatus::Offline );
  const auto away = static_cast< uint8_t >( Common::OnlineStatus::AwayfromKeyboard );
  pOwner->setConnected( false );
  pOwner->setOnlineStatusMask( offline );
  pOwner->setOnlineStatusCustomMask( offline | ( 1ULL << away ) );
  if( pOwner->getOnlineStatus() != Common::OnlineStatus::Offline )
    return false;
  pOwner->setConnected( true );
  if( ( pOwner->getFullOnlineStatusMask() & offline ) || PlayerSpawnPacket( *pOwner, *pScout ).data().OnlineStatus != away )
    return false;
  pOwner->setOnlineStatusCustomMask( 0 );
  if( PlayerSpawnPacket( *pOwner, *pScout ).data().OnlineStatus != online )
    return false;
  Logger::info( "Non-party player, visitor, reconnect and AFK nameplate statuses passed" );

  const auto initial = pScout->getPos();
  float travelled = 0.f;
  for( uint64_t tick = 1100; tick <= 31000; tick += 100 )
  {
    LivingWorld::simulate( *pOwner, tick, { 0, 3, true } );
    travelled = std::max( travelled, Common::Util::distance( initial, pScout->getPos() ) );
  }
  LivingWorld::logout( *pOwner );
  if( travelled < 3.f || LivingWorld::visitor( *pOwner, 0 ) || LivingWorld::inspect( *pOwner, pScout->getId() ) ||
      LivingWorld::findByCharacterId( *pOwner, pScout->getCharacterId() ) )
    return false;
  LivingWorld::simulate( *pOwner, 32000, { 0, 1, false } );
  auto pHunter = LivingWorld::visitor( *pOwner, 0 );
  if( !pHunter || pHunter->getName() == pScout->getName() || pHunter->getName() == pOther->getName() )
    return false;

  auto pPreyInfo = std::make_shared< Common::BNpcCacheEntry >();
  pPreyInfo->BaseId = 32;
  pPreyInfo->NameId = 32;
  pPreyInfo->Level = pHunter->getLevel();
  pPreyInfo->x = pHunter->getPos().x + 1.5f;
  pPreyInfo->y = pHunter->getPos().y;
  pPreyInfo->z = pHunter->getPos().z;
  auto pPrey = std::make_shared< Entity::BNpc >( 0x4ffffff8, pPreyInfo, *pZone, 10000, Common::Enemy );
  pZone->pushActor( pPrey );
  pOwner->addInRangeActor( pPrey );
  pPrey->addInRangeActor( pOwner );
  const auto preyHp = pPrey->getHp();
  const auto ownerExp = pOwner->getCurrentExp();
  for( uint64_t tick = 32100; tick <= 46000 && pPrey->getHp() == preyHp; tick += 100 )
  {
    LivingWorld::simulate( *pOwner, tick, { 0, 1, false } );
    if( auto pCast = pHunter->getCurrentAction() )
    {
      pCast->execute();
      pHunter->setCurrentAction( nullptr );
    }
    auto& tasks = Common::Service< Manager::TaskMgr >::ref();
    tasks.update( Common::Util::getTimeMs() );
    tasks.update( Common::Util::getTimeMs() + 301 );
  }
  if( pPrey->getHp() >= preyHp || pPrey->hateListGetHighest() != pHunter || pOwner->isInCombat() ||
      pPrey->lookupTargetById( pHunter->getId() ) != pHunter )
  {
    Logger::error( "Visitor hunt failed: {} level {}, prey HP {} of {}, target {}", pHunter->getName(), pHunter->getLevel(),
                   pPrey->getHp(), preyHp, pHunter->getTargetId() );
    return false;
  }
  pOwner->setTargetId( pPrey->getId() );
  LivingWorld::simulate( *pOwner, 46100, { 0, 1, false } );
  if( !pPrey->hateListHasActor( pHunter ) || !pHunter->canResolveAction( *pPrey ) ||
      !pPrey->canResolveAction( *pHunter ) || pPrey->hateListHasActor( pOwner ) || pOwner->getCurrentExp() != ownerExp )
    return false;

  // A single contribution counts even if the visitor claimed the monster and finishes it.
  pOwner->initInventory();
  auto& soil = pOwner->getQuestByIndex( 0 );
  soil = World::Quest( 130, 1, 0 ); // Soil Despoilers, defeat microchus.
  Entity::applyCombatDamage( *pPrey, pOwner, 1, 1, false );
  LivingWorld::simulate( *pOwner, 46200, { 0, 1, false } );
  if( !pPrey->hateListHasActor( pOwner ) || !pPrey->hateListHasActor( pHunter ) ||
      pPrey->getFirstAttack().id != pHunter->getId() || !pHunter->canResolveAction( *pPrey ) )
    return false;
  Entity::applyCombatDamage( *pPrey, pHunter, pPrey->getHp(), 1, false );
  LivingWorld::simulate( *pOwner, 46300, { 0, 1, false } );
  if( pPrey->isAlive() || soil.getUI8AL() != 1 || pOwner->getCurrentExp() <= ownerExp || pHunter->canResolveAction( *pPrey ) )
    return false;
  soil = {};
  pOwner->setCurrentExp( ownerExp );
  pOwner->setTargetId( Common::INVALID_GAME_OBJECT_ID64 );
  LivingWorld::logout( *pOwner );
  pZone->removeActor( pPrey );
  Logger::info( "Visitor routes, roster rotation, shared combat, quest kill credit and logout passed" );

  pOwner->setLevel( 1 );
  persist( partyFolder + "123-0-1.progress", "55 999" ); // Stale progression must not affect a new summon.
  persist( partyFolder + "123.party", "1 19 1" );
  update( *pOwner, 300 );
  update( *pOwner, 800 );
  const std::string tip = loginMessage( rosters.at( 123 ).lineup );
  if( tip.find( "!vparty call" ) == std::string::npos || tip.find( "!vparty help" ) == std::string::npos ||
      !handleCommand( *pOwner, "!vparty list" ) || pOwner->getPartyId() || find( FIRST_COMPANION_ID ) ||
      !handleCommand( *pOwner, "!vparty call" ) )
    return false;
  auto& companions = rosters.at( 123 ).companions;
  if( !companions[ 0 ].teleportOnSpawn )
    return false;
  update( *pOwner, 1000 );
  auto pFirst = companions[ 0 ].pActor;
  auto pThird = companions[ 2 ].pActor;
  if( !pFirst || !pThird || !companions[ 1 ].pActor || companions[ 1 ].pActor->getClass() != Common::ClassJob::Paladin || !companions[ 0 ].visible || !pOwner->getPartyId() ||
      pFirst->getLevel() != 1 || pFirst->getCurrentExp() != 0 || pFirst->getPartyId() != pOwner->getPartyId() )
    return false;

  auto spawn = std::make_shared< PlayerSpawnPacket >( *pFirst, *pOwner );
  const auto originalFlags = spawn->data().Flag;
  auto arrival = teleportSpawn( spawn );
  if( companions[ 0 ].teleportOnSpawn || arrival.size() != 2 || arrival.front() != spawn ||
      spawn->data().Flag != ( originalFlags | 0x20 ) || arrival.back()->getSourceActor() != pFirst->getId() )
    return false;
  auto reveal = std::dynamic_pointer_cast< ActorControlPacket >( arrival.back() );
  if( !reveal || reveal->data().category != Network::ActorControl::Appear || reveal->data().param1 != 3 )
    return false;

  if( !pOwner->markTarget( 0, pOwner->getId() ) || pOwner->m_targetMarks[ 0 ] != pOwner->getId() ||
      !pOwner->markTarget( 13, pOwner->getId() ) || pOwner->m_targetMarks[ 0 ] ||
      pOwner->m_targetMarks[ 13 ] != pOwner->getId() || pOwner->markTarget( 14, pOwner->getId() ) ||
      !pOwner->markTarget( 13, Common::INVALID_GAME_OBJECT_ID ) || pOwner->m_targetMarks[ 13 ] )
    return false;
  Logger::info( "Target marker set, replace and clear passed" );
  if( pThird->getCurrentExp() || !pFirst->getMaxHp() ||
      pFirst->getStatValue( Common::BaseParam::Strength ) == 0 )
    return false;
  if( handleCommand( *pOwner, "!help" ) || handleCommand( *pOwner, "!call" ) ||
      !handleCommand( *pOwner, "!vparty" ) || !handleCommand( *pOwner, "!vparty list" ) )
    return false;
  handleCommand( *pOwner, "!vparty dismiss 2" );
  if( find( FIRST_COMPANION_ID + 1 ) )
    return false;
  if( pFirst->getStatValue( Common::BaseParam::Vitality ) == pThird->getStatValue( Common::BaseParam::Vitality ) &&
      pFirst->getStatValue( Common::BaseParam::Strength ) == pThird->getStatValue( Common::BaseParam::Strength ) &&
      pFirst->getStatValue( Common::BaseParam::Intelligence ) ==
              pThird->getStatValue( Common::BaseParam::Intelligence ) )
    return false;
  companions[ 0 ].shield = 7;
  companions[ 0 ].shieldUntil = Common::Util::getTimeMs() + 5000;
  pOwner->takeDamage( 15, false );
  if( pOwner->getHp() != 92 || absorb( *pOwner, 15 ) != 15 )
    return false;
  companions[ 0 ].nextAction = 4500;
  handleCommand( *pOwner, "!vparty dismiss 01" );
  if( find( FIRST_COMPANION_ID ) || companions[ 0 ].visible || !companions[ 0 ].departureUntil ||
      !pOwner->hasSpawnedActor( FIRST_COMPANION_ID ) || find( FIRST_COMPANION_ID + 2 ) != pThird ||
      partyMgr.getParty( pOwner->getPartyId() )->PartyCount != 2 )
    return false;
  handleCommand( *pOwner, "!vparty call   eDRIC Valmont  " );
  if( companions[ 0 ].departureUntil || pOwner->hasSpawnedActor( FIRST_COMPANION_ID ) || !companions[ 0 ].teleportOnSpawn )
    return false;
  update( *pOwner, 1300 );
  if( !find( FIRST_COMPANION_ID ) || find( FIRST_COMPANION_ID )->getCurrentExp() || !companions[ 0 ].visible ||
      companions[ 0 ].nextAction != 4500 || partyMgr.getParty( pOwner->getPartyId() )->PartyCount != 3 )
    return false;
  const auto starterItemLevel = pThird->getItemLevel();
  const auto initialParty = pOwner->getPartyId();
  auto pDistant = find( FIRST_COMPANION_ID );
  pDistant->setPos( start.x + 50.f, start.y, start.z, false );
  pOwner->setLevel( 20 );
  const auto& events = Common::Service< WorldServer >::ref().playerEvents();
  events.jobLevelChanged.publish( { *pOwner, Common::ClassJob::Gladiator, 1, 20 } );
  if( pThird->getLevel() != 20 || pDistant->getLevel() != 20 || pThird->getItemLevel() <= starterItemLevel ||
      pThird->getCurrentExp() || pDistant->getCurrentExp() || pOwner->getPartyId() != initialParty ||
      find( FIRST_COMPANION_ID + 2 ) != pThird || companions[ 0 ].nextAction != 4500 )
    return false;
  handleCommand( *pOwner, "!vparty dismiss all" );
  const auto expiry = companions[ 0 ].departureUntil;
  if( !expiry || pOwner->getPartyId() || find( FIRST_COMPANION_ID ) )
    return false;
  update( *pOwner, expiry - 100 );
  if( !pOwner->hasSpawnedActor( FIRST_COMPANION_ID ) )
    return false;
  update( *pOwner, expiry );
  if( pOwner->hasSpawnedActor( FIRST_COMPANION_ID ) || companions[ 0 ].departureUntil ||
      pOwner->hasCondition( Common::PlayerCondition::BetweenAreas ) )
    return false;
  Logger::info( "Companion arrival, fast recall and last-member departure cleanup passed" );
  logout( *pOwner );
  if( !loginAndCall( *pOwner, 1600 ) )
    return false;
  auto pRestored = find( FIRST_COMPANION_ID + 2 );
  if( !pRestored || pRestored->getLevel() != pThird->getLevel() ||
      pRestored->getCurrentExp() != pThird->getCurrentExp() || pRestored->getMaxHp() != pThird->getMaxHp() )
    return false;
  Logger::info( "Companion owner-level sync, unrestricted jobs, gear and reload passed" );
  logout( *pOwner );
  if( pOwner->getPartyId() || find( FIRST_COMPANION_ID ) )
    return false;

  pOwner->setLevel( 1 );
  OfflineRoster::Lineup team{};
  for( size_t i = 0; i < team.size(); ++i )
    team[ i ] = { OfflineRoster::starters[ i + 1 ], static_cast< int >( i % 6 ) + 1, true,
                  OfflineRoster::suggestions[ i ] };
  team[ 6 ].name = "K'ara Moon";
  team[ 6 ].role = OfflineRoster::Healer;
  team[ 6 ].distance = 2;
  team[ 6 ].targetRange = OfflineRoster::Max;
  team[ 6 ].rules[ 0 ] = { OfflineRoster::LeaderCritical, OfflineRoster::Heal, true };
  team[ 6 ].rules[ 1 ] = { OfflineRoster::Finish, OfflineRoster::Attack };
  persist( partyFolder + "123.party", OfflineRoster::write( team ) );
  pOwner->m_hp = 25;
  if( !loginAndCall( *pOwner, 1900 ) )
    return false;
  auto& tactics = rosters.at( 123 ).lineup[ 6 ];
  auto pSupport = find( FIRST_COMPANION_ID + 6 );
  if( !pSupport || pSupport->hasAction() )
    return false;
  // A level 1 Arcanist cannot use Physick. Exercise the same gambit at its unlock level.
  pOwner->setLevel( 4 );
  update( *pOwner, 2000 );
  if( !pSupport->hasAction() || pSupport->getCurrentAction()->getId() != 190 ||
      pSupport->getCurrentAction()->getTargetId() != pOwner->getId() ||
      tactics.distance != 2 || tactics.targetRange != OfflineRoster::Max || pOwner->getHp() != 25 ||
      OfflineRoster::decide( tactics, 20, 10, true, true, true ) != OfflineRoster::Heal ||
      OfflineRoster::decide( tactics, 50, 10, true, true, true ) != OfflineRoster::Attack ||
      OfflineRoster::decide( tactics, 50, 80, true, true, true ) != OfflineRoster::Heal ||
      OfflineRoster::decide( tactics, 50, 0, true, false, false ) != OfflineRoster::Wait ||
      OfflineRoster::decide( team[ 1 ], 50, 100, true, true, true ) != OfflineRoster::Guard )
    return false;
  // Mounting interrupts an ongoing heal and blocks the next support decision.
  pOwner->setMount( 1 );
  update( *pOwner, 2100 );
  for( const auto& companion : rosters.at( 123 ).companions )
  {
    const auto& rider = companion.pActor;
    if( !rider || rider->getCurrentMount() != 1 || rider->getStatus() != Common::ActorStatus::Mounted ||
        rider->hasAction() || rider->isAutoattackOn() )
      return false;
  }
  pOwner->setLevel( 1 );
  syncLevels( *pOwner );
  pOwner->m_hp = 100;
  auto custom = tactics;
  custom.rules[ 0 ].outsideCombat = false;
  custom.rules[ 1 ] = { OfflineRoster::Always, OfflineRoster::Attack, true };
  if( OfflineRoster::decide( custom, 10, 0, true, false, false ) != OfflineRoster::Wait )
    return false;
  custom.rules[ 2 ] = { OfflineRoster::Always, OfflineRoster::Guard, true };
  if( OfflineRoster::decide( custom, 10, 0, true, false, false ) != OfflineRoster::Guard ||
      OfflineRoster::decide( custom, 10, 0, false, false, false ) != OfflineRoster::Wait )
    return false;
  std::istringstream legacy( "XIVPARTY3\n6 1 1 \"Test Healer\" 0 1 0 0 0 0 0 0\n"
                             "5 2 1 \"Test Archer\" 2 2 2 3 0 0 0 0\n" );
  const auto upgraded = OfflineRoster::read( legacy );
  if( upgraded[ 0 ].rules[ 0 ].action != OfflineRoster::HealParty || !upgraded[ 0 ].rules[ 0 ].outsideCombat ||
      upgraded[ 1 ].rules[ 0 ].action != OfflineRoster::Wait || upgraded[ 1 ].rules[ 0 ].outsideCombat ||
      upgraded[ 1 ].distance != 2 || upgraded[ 1 ].targetRange != OfflineRoster::Mid )
    return false;
  std::istringstream oldHealers( "XIVPARTY5\n6 1 1 \"Test Healer\" 0 0 2 6 1 1 5 0 0 0 0 0\n"
                                 "6 1 1 \"Custom Healer\" 0 0 2 1 1 1 5 0 0 0 0 0\n" );
  const auto healers = OfflineRoster::read( oldHealers );
  std::istringstream saved( OfflineRoster::write( healers ) );
  const auto restoredHealers = OfflineRoster::read( saved );
  if( OfflineRoster::decide( restoredHealers[ 0 ], 100, 100, false, false, false, 69 ) != OfflineRoster::HealParty ||
      OfflineRoster::decide( restoredHealers[ 0 ], 100, 100, false, false, false, 70 ) != OfflineRoster::Wait ||
      OfflineRoster::decide( restoredHealers[ 1 ], 30, 100, false, false, false, 10 ) != OfflineRoster::Heal )
    return false;
  for( const auto condition : { OfflineRoster::SelfLowMp, OfflineRoster::EnemyCasting, OfflineRoster::EnemyGroup,
                                OfflineRoster::SelfAfflicted, OfflineRoster::DutyObjective } )
  {
    auto configured = healers;
    configured[ 0 ].rules[ 0 ] = { condition, OfflineRoster::Wait, false };
    std::istringstream settings( OfflineRoster::write( configured ) );
    const auto restored = OfflineRoster::read( settings );
    if( restored[ 0 ].rules[ 0 ].condition != condition ||
        OfflineRoster::decide( restored[ 0 ], 100, 100, true, true, true, 100, { 29, true, 3, true, true } ) != OfflineRoster::Wait ||
        OfflineRoster::decide( restored[ 0 ], 100, 100, true, true, true, 100, { 30, false, 2, false, false } ) == OfflineRoster::Wait )
      return false;
  }
  if( Action::facingFrom( {}, 0.f, { 0.f, 0.f, 1.f } ) != Action::Facing::Front ||
      Action::facingFrom( {}, 0.f, { -1.f, 0.f, 0.f } ) != Action::Facing::Flank ||
      Action::facingFrom( {}, 0.f, { 0.f, 0.f, -1.f } ) != Action::Facing::Rear ||
      Action::facingFrom( {}, 1.5707963f, { -1.f, 1.f, 0.f } ) != Action::Facing::Rear ||
      Action::facingFrom( {}, 0.f, {} ) != Action::Facing::Any )
    return false;
  Logger::info( "Role and gambit priority tests passed" );

  auto pFullParty = partyMgr.getParty( pOwner->getPartyId() );
  if( !pFullParty || pFullParty->PartyCount != 8 || partyMgr.getPartyMembers( *pFullParty ).size() != 8 )
    return false;
  for( size_t i = 0; i < team.size(); ++i )
  {
    auto pMember = find( FIRST_COMPANION_ID + i );
    if( !pMember || pMember->getName() != team[ i ].name ||
        static_cast< int >( pMember->getClass() ) != team[ i ].job || pMember->getLookAt( 0 ) != team[ i ].race ||
        pMember->getLookAt( 4 ) != 2 * team[ i ].race - 1 ||
        !pMember->getModelForSlot( Common::GearModelSlot::ModelBody ) || pMember->getLevel() != 1 ||
        pMember->getCurrentExp() || !rosters.at( 123 ).companions[ i ].visible )
      return false;
  }

  auto pExtra = Entity::make_Player();
  pExtra->setId( FIRST_COMPANION_ID + 7 );
  partyMgr.onJoin( *pExtra, *pOwner );
  if( pExtra->getPartyId() || pFullParty->PartyCount != 8 )
    return false;
  handleCommand( *pOwner, "!vparty dismiss 8" );
  handleCommand( *pOwner, "!vparty dismiss Missing Member" );
  handleCommand( *pOwner, "!vparty invalid" );
  if( pFullParty->PartyCount != 8 )
    return false;

  // An unmapped area keeps the roster but must release the old crowd.
  pOwner->setTerritoryId( 0xffffffff );
  update( *pOwner, 2200 );
  if( rosters.at( 123 ).pNavigation || rosters.at( 123 ).companions[ 0 ].visible )
    return false;
  pOwner->setTerritoryId( pZone->getGuId() );
  update( *pOwner, 2300 );
  if( !rosters.at( 123 ).pNavigation || !rosters.at( 123 ).companions[ 0 ].visible )
    return false;
  {
    // Move both the actor and its crowd agent to a distant Central Shroud slope.
    // Moving only the actor would let normal movement mask a stale route.
    auto& field = rosters.at( 123 );
    auto member = field.companions[ 0 ].pActor;
    const auto nearby = field.companions[ 1 ].pActor->getPos();
    const auto spawnId = pOwner->getSpawnIdForActorId( member->getId() );
    const Common::Vector3 slope{ 106.555f, 16.1973f, -262.986f };
    Common::Vector3 floor{};
    if( !field.pNavigation->place( 0, slope, slope, floor ) || Common::Util::distance( floor, start ) <= 30.f )
      return false;
    member->Chara::setPos( floor, false );
    update( *pOwner, 2400 );
    if( !field.companions[ 0 ].visible || field.companions[ 0 ].pActor != member ||
        member->getCurrentMount() != 1 || member->getStatus() != Common::ActorStatus::Mounted ||
        !pOwner->hasSpawnedActor( member->getId() ) || pOwner->getSpawnIdForActorId( member->getId() ) != spawnId ||
        Common::Util::distance( member->getPos(), start ) > 7.f ||
        !field.pNavigation->sample( 0, floor ) || Common::Util::distance( floor, member->getPos() ) > 0.1f ||
        Common::Util::distance( field.companions[ 1 ].pActor->getPos(), nearby ) > 1.f )
      return false;
    Logger::info( "Distant companion rejoined without replacing the actor or moving nearby allies" );
  }
  handleCommand( *pOwner, "!vparty call all" );
  if( pFullParty->PartyCount != 8 )
    return false;
  persist( partyFolder + "123.parties", "37 0" );
  if( !handleCommand( *pOwner, "!vparty switch" ) || pFullParty->PartyCount != 8 ||
      !handleCommand( *pOwner, "!vparty save full" ) ||
      !handleCommand( *pOwner, "!vparty call light" ) || pFullParty->PartyCount != 4 ||
      !rosters.at( 123 ).companions[ 5 ].pActor || rosters.at( 123 ).companions[ 1 ].pActor ||
      !handleCommand( *pOwner, "!vparty full" ) || pFullParty->PartyCount != 8 )
    return false;
  if( !handleCommand( *pOwner, "!vparty switch light" ) || pFullParty->PartyCount != 4 ||
      !handleCommand( *pOwner, "!vparty switch all" ) || pFullParty->PartyCount != 4 ||
      !handleCommand( *pOwner, "!vparty switch full" ) || pFullParty->PartyCount != 8 ||
      !handleCommand( *pOwner, "!vparty switch" ) || pFullParty->PartyCount != 4 ||
      !rosters.at( 123 ).companions[ 5 ].pActor || rosters.at( 123 ).companions[ 1 ].pActor ||
      !handleCommand( *pOwner, "!vparty switch" ) || pFullParty->PartyCount != 8 )
    return false;
  handleCommand( *pOwner, "!vparty dismiss 2" );
  if( !handleCommand( *pOwner, "!vparty switch" ) || pFullParty->PartyCount != 7 ||
      !handleCommand( *pOwner, "!vparty switch full" ) || pFullParty->PartyCount != 8 )
    return false;
  persist( partyFolder + "123.parties", "0 0" );
  handleCommand( *pOwner, "!vparty dismiss K'ara Moon" );
  if( find( FIRST_COMPANION_ID + 6 ) || pFullParty->PartyCount != 7 )
    return false;
  handleCommand( *pOwner, "!vparty dismiss all" );
  if( pOwner->getPartyId() || find( FIRST_COMPANION_ID ) || partyMgr.getParty( pFullParty->PartyID ) )
    return false;
  auto& chatChannelMgr = Common::Service< Manager::ChatChannelMgr >::ref();
  if( chatChannelMgr.isChannelValid( pFullParty->ChatChannel ) )
    return false;

  for( int cycle = 0; cycle < 10; ++cycle )
  {
    handleCommand( *pOwner, "!vparty call all" );
    update( *pOwner, 2500 + cycle * 300 );
    auto pParty = partyMgr.getParty( pOwner->getPartyId() );
    if( !pParty || pParty->PartyCount != 8 || !rosters.at( 123 ).companions[ 6 ].visible )
      return false;
    if( cycle == 0 )
    {
      const auto savedLevel = pOwner->getLevel();
      const auto savedGc = pOwner->getGc();
      pOwner->setGrandCompany( 1 );
      pOwner->setLevel( 25 );
      auto other = Entity::make_Player();
      other->m_characterId = 0x7ffb000000000123ULL;
      other->setId( FIRST_COMPANION_ID - 2 );
      std::strcpy( other->m_name, "Petition Test" );
      std::vector< std::string > companionNames;
      std::vector< uint32_t > companionActorIds;
      for( size_t i = 0; i < 3; ++i )
      {
        const auto& companion = rosters.at( 123 ).companions[ i ];
        if( !companion.visible || !companion.pActor )
          return false;
        companionNames.push_back( companion.pActor->getName() );
        companionActorIds.push_back( companion.pActor->getId() );
      }
      if( !playerMgr.m_playerMapByCharacterId.emplace( pOwner->getCharacterId(), pOwner ).second )
        return false;
      const bool fcPassed = testFreeCompany( *pOwner, *other, companionNames, companionActorIds );
      playerMgr.m_playerMapByCharacterId.erase( pOwner->getCharacterId() );
      pOwner->setGrandCompany( savedGc );
      pOwner->setLevel( savedLevel );
      if( !fcPassed )
      {
        Logger::error( "Free Company lifecycle failed" );
        return false;
      }
      auto rider = find( FIRST_COMPANION_ID + 6 );
      if( !rider )
        return false;
      PlayerSpawnPacket mountedSpawn( *rider, *pOwner );
      if( mountedSpawn.data().Mount.Id != 1 ||
          mountedSpawn.data().Mode != static_cast< uint8_t >( Common::ActorStatus::Mounted ) )
        return false;
      if( !testMountPackets( pOwner->getId() ) )
      {
        Logger::error( "Mount packet or dismount acknowledgement failed" );
        return false;
      }
      pOwner->setMount( 0 );
      update( *pOwner, 2600 );
      for( const auto& companion : rosters.at( 123 ).companions )
        if( !companion.pActor || companion.pActor->getCurrentMount() ||
            companion.pActor->getStatus() != Common::ActorStatus::Idle )
          return false;
      if( std::getenv( "XIV_FC_TEST_ONLY" ) )
      {
        logout( *pOwner );
        playerMgr.m_playerMapById.erase( pOwner->getId() );
        partyFolder = original;
        Logger::info( "Free Company focused test passed" );
        return true;
      }
      Logger::info( "Vparty chocobo summon, cast interruption, regroup, mounted spawn and dismount passed" );
    }
    handleCommand( *pOwner, "!vparty dismiss all" );
    if( chatChannelMgr.isChannelValid( pParty->ChatChannel ) || pOwner->getPartyId() ||
        find( FIRST_COMPANION_ID + 6 ) )
      return false;
  }
  handleCommand( *pOwner, "!vparty call" );
  update( *pOwner, 5300 );
  if( !pOwner->getPartyId() || partyMgr.getParty( pOwner->getPartyId() )->PartyCount != 8 ||
      !rosters.at( 123 ).companions[ 6 ].visible || !dismissByName( *pOwner, "K'ara Moon" ) )
    return false;

  auto& roster = rosters.at( 123 );
  auto pWaiting = roster.companions[ 0 ].pActor;
  auto pInn = territoryMgr.getTerritoryByTypeId( 179 );
  if( !pInn || !pWaiting )
    return false;
  for( uint16_t type : { 128, 129, 130, 131, 133, 418, 419 } )
  {
    auto pDistrict = territoryMgr.getTerritoryByTypeId( type );
    if( !pDistrict )
      return false;
    pOwner->setTerritoryId( pDistrict->getGuId() );
    pOwner->setTerritoryTypeId( type );
    update( *pOwner, roster.nextUpdate );
    const auto& point = roster.waitingPoint;
    Logger::info( "Town {} waiting point ({}, {}, {}), visible {}", type, point.x, point.y, point.z,
                  roster.companions[ 0 ].visible );
    if( roster.travel != TravelMode::WaitInTown )
      return false;
  }
  pOwner->setTerritoryId( pCity->getGuId() );
  pOwner->setTerritoryTypeId( pCity->getTerritoryTypeId() );
  update( *pOwner, roster.nextUpdate );
  if( roster.travel != TravelMode::WaitInTown || !roster.companions[ 0 ].visible ||
      Common::Util::distance( pWaiting->getPos(), roster.waitingPoint ) > 7.f )
    return false;
  const auto plaza = roster.waitingPoint;
  pOwner->setPos( plaza, false );
  LivingWorld::logout( *pOwner );
  {
    const VisitorRules cityRules{ 1, 0, false };
    LivingWorld::simulate( *pOwner, 1000, cityRules );
    auto resident = LivingWorld::visitor( *pOwner, 0 );
    if( !resident )
      return false;
    resident->setHp( 0 );
    resident->setStatus( Common::ActorStatus::Dead );
    LivingWorld::simulate( *pOwner, 1100, cityRules );
    LivingWorld::simulate( *pOwner, 25000, cityRules );
    if( resident->isAlive() )
      return false;
    LivingWorld::simulate( *pOwner, 25200, cityRules );
    if( !resident->isAlive() || resident->getHp() != resident->getMaxHp() ||
        LivingWorld::visitor( *pOwner, 0 ) != resident || Common::Util::distance( resident->getPos(), plaza ) > 95.f )
    {
      Logger::error( "Visitor failed to return at the Gridania plaza after waiting for a raise" );
      return false;
    }
    LivingWorld::logout( *pOwner );
    Logger::info( "Visitor return after waiting for a raise passed" );
  }
  LivingWorld::simulate( *pOwner, 900, { 0, 7, false } );
  if( LivingWorld::visitor( *pOwner, 0 ) )
    return false;
  LivingWorld::logout( *pOwner );
  for( uint64_t tick = 1000; tick <= 10000; tick += 100 )
    LivingWorld::simulate( *pOwner, tick, { 7, 0, false } );
  if( !LivingWorld::visitor( *pOwner, 0 ) || !LivingWorld::visitor( *pOwner, 6 ) )
    return false;
  std::set< std::string > residents;
  for( uint64_t tick = 10100; tick <= 220000; tick += 100 )
  {
    LivingWorld::simulate( *pOwner, tick, { 7, 0, false } );
    for( size_t i = 0; i < 7; ++i )
    {
      if( auto pVisitor = LivingWorld::visitor( *pOwner, i ) )
        residents.insert( pVisitor->getName() );
    }
  }
  LivingWorld::logout( *pOwner );
  std::ifstream journal( partyFolder + "123.journeys" );
  AdventurerLife::Journal history;
  history.read( journal );
  uint32_t trips = 0;
  size_t completed = 0;
  for( size_t i = 0; i < AdventurerLife::rosterSize; ++i )
  {
    trips += history.journeys[ i ];
    completed += history.completed[ i ].size();
  }
  journal.close();
  Logger::info( "Gridania rotation: {} adventurers, {} recorded quest turn-ins, {} journeys", residents.size(), completed, trips );
  // Eleven saved journeys, one shared field kill and the new city turn-ins.
  if( residents.size() <= 7 || !completed || trips != 12 + completed )
    return false;
  pOwner->setPos( plaza.x + 60.f, plaza.y, plaza.z, false );
  for( int i = 0; i < 20; ++i )
  {
    pCity->getNaviProvider()->update( 0.1f );
    update( *pOwner, roster.nextUpdate );
  }
  if( Common::Util::distance( pWaiting->getPos(), plaza ) > 7.f )
    return false;
  Logger::info( "Companions waited in town at ({}, {}, {})", plaza.x, plaza.y, plaza.z );

  pOwner->setTerritoryId( pInn->getGuId() );
  pOwner->setTerritoryTypeId( pInn->getTerritoryTypeId() );
  LivingWorld::simulate( *pOwner, 10100, { 7, 7, true } );
  if( LivingWorld::visitor( *pOwner, 0 ) || LivingWorld::visitor( *pOwner, 6 ) )
    return false;
  LivingWorld::logout( *pOwner );
  Logger::info( "Town population and private area cleanup passed" );
  update( *pOwner, roster.nextUpdate );
  if( roster.travel != TravelMode::StayOutside || roster.pNavigation || roster.companions[ 0 ].visible ||
      pWaiting->getTerritoryId() != pCity->getGuId() || !pOwner->getPartyId() )
    return false;

  // Use a real low-level reward with no inventory or currency changes.
  auto pLeveling = roster.companions[ 1 ].pActor;
  pOwner->setLevel( 20 );
  syncLevels( *pOwner );
  pOwner->setCurrentExp( 0 );
  Manager::QuestMgr quests;
  uint16_t rewardQuestId = 0;
  for( const auto& [ id, pQuest ] : exd.getRows< Excel::Quest >() )
  {
    const auto& data = pQuest->data();
    if( !data.ClassLevel || data.ClassLevel > 5 || !data.Reward.ExpBonus || data.Reward.Gil ||
        std::any_of( std::begin( data.Reward.Item ), std::end( data.Reward.Item ), []( auto item ) { return item != 0; } ) )
      continue;
    rewardQuestId = static_cast< uint16_t >( id );
    if( quests.giveQuestRewards( *pOwner, rewardQuestId, UINT32_MAX ) && pOwner->getCurrentExp() )
      break;
  }
  const auto earned = pOwner->getCurrentExp();
  if( !earned || pWaiting->getCurrentExp() || pLeveling->getCurrentExp() || pLeveling->getLevel() != 20 )
    return false;
  handleCommand( *pOwner, "!vparty call 7" );
  update( *pOwner, roster.nextUpdate );
  auto pRecalled = find( FIRST_COMPANION_ID + 6 );
  if( !pRecalled || pRecalled->getCurrentExp() || pRecalled->getLevel() != 20 || roster.companions[ 6 ].visible ||
      pRecalled->getTerritoryId() == pInn->getGuId() )
    return false;
  handleCommand( *pOwner, "!vparty dismiss 1" );
  handleCommand( *pOwner, "!vparty call 1" );
  pOwner->setTerritoryId( pZone->getGuId() );
  pOwner->setTerritoryTypeId( pZone->getTerritoryTypeId() );
  pOwner->setPos( start, false );
  update( *pOwner, roster.nextUpdate );
  auto pReturned = find( FIRST_COMPANION_ID );
  if( !pReturned || pReturned->getCurrentExp() != pWaiting->getCurrentExp() ||
      pReturned->getLevel() != pWaiting->getLevel() || !roster.companions[ 0 ].visible ||
      !roster.companions[ 6 ].visible || roster.travel != TravelMode::Follow )
    return false;
  Logger::info( "Private area, player-only quest EXP ({}), recall and regrouping passed", earned );
  logout( *pOwner );

  // The same quest must pay the Gladiator reward even with different activity rates.
  for( const auto job : { Common::ClassJob::Carpenter, Common::ClassJob::Miner, Common::ClassJob::Botanist,
                          Common::ClassJob::Fisher } )
  {
    pOwner->setClassJob( job );
    pOwner->setLevel( 20 );
    pOwner->setCurrentExp( 0 );
    if( !quests.giveQuestRewards( *pOwner, rewardQuestId, UINT32_MAX ) || pOwner->getCurrentExp() != earned )
      return false;
  }
  pOwner->setClassJob( Common::ClassJob::Gladiator );
  Logger::info( "Quest EXP matched across combat, crafting and gathering jobs ({} EXP)", earned );

  team[ 0 ].job = 1;
  team[ 1 ].active = false;
  team[ 2 ].name = "invalid123";
  team[ 3 ].name = "local test";
  team[ 4 ].race = 7;
  team[ 5 ].name = "edric valmont";
  persist( partyFolder + "123.party", OfflineRoster::write( team ) );
  update( *pOwner, 2500 );
  if( pOwner->getPartyId() || !handleCommand( *pOwner, "!vparty call 1" ) ||
      !handleCommand( *pOwner, "!vparty call 7" ) )
    return false;
  if( !find( FIRST_COMPANION_ID ) || find( FIRST_COMPANION_ID )->getCurrentExp() ||
      !find( FIRST_COMPANION_ID + 6 ) )
    return false;
  for( int i = 1; i <= 5; ++i )
  {
    if( find( FIRST_COMPANION_ID + i ) )
      return false;
  }
  handleCommand( *pOwner, "!vparty call 2" );
  if( !find( FIRST_COMPANION_ID + 1 ) || partyMgr.getParty( pOwner->getPartyId() )->PartyCount != 4 )
    return false;
  handleCommand( *pOwner, "!vparty dismiss" );
  handleCommand( *pOwner, "!vparty call 7" );
  if( !pOwner->getPartyId() || !find( FIRST_COMPANION_ID + 6 ) || find( FIRST_COMPANION_ID ) )
    return false;
  handleCommand( *pOwner, "!vparty dismiss 7" );
  if( pOwner->getPartyId() || find( FIRST_COMPANION_ID + 6 ) )
    return false;
  logout( *pOwner );
  update( *pOwner, 2800 );
  if( pOwner->getPartyId() || !handleCommand( *pOwner, "!vparty call 1" ) ||
      !handleCommand( *pOwner, "!vparty call 7" ) )
    return false;
  if( !find( FIRST_COMPANION_ID ) || find( FIRST_COMPANION_ID + 1 ) || !find( FIRST_COMPANION_ID + 6 ) )
    return false;

  auto pSynced = find( FIRST_COMPANION_ID );
  const auto highLevelHp = pSynced->getMaxHp();
  pOwner->setClassJob( Common::ClassJob::Archer );
  pOwner->setLevel( 1 );
  events.classJobUpdated.publish( { *pOwner, Common::ClassJob::Gladiator, Common::ClassJob::Archer } );
  const auto startingHp = pSynced->getMaxHp();
  if( pSynced->getLevel() != 1 || startingHp >= highLevelHp || pSynced->getCurrentExp() )
    return false;
  handleCommand( *pOwner, "!vparty dismiss 1" );
  handleCommand( *pOwner, "!vparty call 1" );
  auto pCapped = find( FIRST_COMPANION_ID );
  if( !pCapped || pCapped == pSynced || pCapped->getLevel() != 1 || pCapped->getMaxHp() != startingHp ||
      pCapped->getCurrentExp() )
    return false;

  pOwner->setLevel( 2 );
  events.jobLevelChanged.publish( { *pOwner, Common::ClassJob::Archer, 1, 2 } );
  if( pCapped->getLevel() != 2 || pCapped->getMaxHp() <= startingHp )
    return false;
  pOwner->setClassJob( Common::ClassJob::Gladiator );
  update( *pOwner, 2900 );
  if( pCapped->getLevel() != 20 || pCapped->getMaxHp() != highLevelHp || pCapped->getCurrentExp() )
    return false;
  Logger::info( "Companion level sync, job changes, stats and recall passed" );

  auto live = rosters.at( 123 ).lineup;
  const auto partyId = pOwner->getPartyId();
  auto saveLive = [ & ] {
    persist( partyFolder + "123.party", OfflineRoster::write( live ) );
    update( *pOwner, rosters.at( 123 ).nextRosterCheck );
  };
  handleCommand( *pOwner, "!vparty dismiss 7" );
  live[ 0 ].role = OfflineRoster::Healer;
  live[ 0 ].rules[ 0 ] = { OfflineRoster::Always, OfflineRoster::Wait };
  live[ 1 ].active = true;
  saveLive();
  const auto& updated = rosters.at( 123 ).lineup[ 0 ];
  if( updated.role != OfflineRoster::Healer || updated.rules[ 0 ].action != OfflineRoster::Wait ||
      find( FIRST_COMPANION_ID ) != pCapped || !find( FIRST_COMPANION_ID + 1 ) || find( FIRST_COMPANION_ID + 6 ) )
    return false;
  live[ 0 ].name = "Alden Vale";
  live[ 0 ].race = 3;
  live[ 1 ].active = false;
  saveLive();
  if( pCapped->getName() != live[ 0 ].name || pCapped->getLookAt( Common::CharaLook::Race ) != 3 ||
      pCapped->getCurrentExp() || find( FIRST_COMPANION_ID + 1 ) || pOwner->getPartyId() != partyId )
    return false;
  live[ 0 ].job = 6;
  saveLive();
  if( pCapped->getClass() != Common::ClassJob::Conjurer || pCapped->getLevel() != 20 || pCapped->getCurrentExp() )
    return false;
  live[ 0 ].job = 1;
  saveLive();
  if( pCapped->getLevel() != 20 || pCapped->getCurrentExp() || pOwner->getPartyId() != partyId )
    return false;
  Logger::info( "Live party tactics, reserve, dismissal, profile and job changes passed" );
  logout( *pOwner );

  pOwner->m_characterId = 124;
  pOwner->setClassJob( Common::ClassJob::Lancer );
  pOwner->setLevel( 1 );
  update( *pOwner, 2900 );
  bool ok = !pOwner->getPartyId() && !find( FIRST_COMPANION_ID );
  const std::string setup = loginMessage( rosters.at( 124 ).lineup );
  if( setup.find( "launcher's Party page" ) == std::string::npos || setup.find( "!vparty call" ) == std::string::npos )
    return false;
  OfflineRoster::Lineup created{};
  created[ 0 ] = { 5, 1, true, "New Companion" };
  OfflineRoster::applyDefaults( created[ 0 ] );
  auto reserves = created;
  reserves[ 0 ].active = false;
  if( loginMessage( reserves ) != tip )
    return false;
  persist( partyFolder + "124.party", OfflineRoster::write( created ) );
  update( *pOwner, 3400 );
  if( pOwner->getPartyId() || !handleCommand( *pOwner, "!vparty call" ) )
    return false;
  update( *pOwner, 3500 );
  Logger::info( "Manual companion calls, relog, empty roster and reserve-only login tips passed" );
  auto pCreated = find( FIRST_COMPANION_ID );
  if( !pCreated || pCreated->getName() != created[ 0 ].name || pCreated->getLevel() != 1 )
    return false;
  std::istringstream oldTank( "XIVPARTY4\n1 1 1 \"Test Tank\" 1 0 0 5 2 0 5 0 0 0 0 0\n" );
  const auto tank = OfflineRoster::read( oldTank )[ 0 ];
  if( OfflineRoster::decide( tank, 50, 100, true, true, true ) != OfflineRoster::Guard ||
      OfflineRoster::decide( tank, 100, 100, true, true, true ) != OfflineRoster::AutoAttackPartyTarget ||
      OfflineRoster::decide( tank, 100, 100, false, true, true ) != OfflineRoster::AutoAttackPartyTarget ||
      OfflineRoster::decide( tank, 100, 100, false, false, false ) != OfflineRoster::Wait )
    return false;

  // Selecting a neutral enemy must not pull it. Switching engaged targets must not reset the swing timer.
  auto pFirstTarget = std::make_shared< TestEnemy >();
  auto pSecondTarget = std::make_shared< TestEnemy >();
  pFirstTarget->setId( 0x40000001 );
  pSecondTarget->setId( 0x40000002 );
  for( const auto& pTarget : { pFirstTarget, pSecondTarget } )
  {
    pTarget->setTerritoryId( pOwner->getTerritoryId() );
    pTarget->setPos( start, false );
    pOwner->addInRangeActor( pTarget );
    pTarget->addInRangeActor( pOwner );
  }
  const auto& navigation = *rosters.at( 124 ).pNavigation;
  const auto gap = Common::Util::distance( pCreated->getPos(), pFirstTarget->getPos() ) - pFirstTarget->getRadius();
  if( !inActionRange( *pCreated, *pFirstTarget, gap + 0.1f, navigation ) ||
      inActionRange( *pCreated, *pFirstTarget, gap - 0.1f, navigation ) )
    return false;

  // The world loop is not running yet. Deliver the player's deferred action results.
  pOwner->setTargetId( pFirstTarget->getId() );
  update( *pOwner, 3600 );
  if( pOwner->isInCombat() || pCreated->isAutoattackOn() || pFirstTarget->getHp() != 1000 )
    return false;
  pFirstTarget->hateListAdd( pOwner, 1 );
  update( *pOwner, 3700 );
  if( !pOwner->isInCombat() || !pCreated->isInCombat() || pCreated->getStance() != Common::Stance::Active ||
      pOwner->hasCondition( Common::PlayerCondition::OutOfCombat ) ||
      pCreated->hasCondition( Common::PlayerCondition::OutOfCombat ) )
    return false;
  for( uint64_t time = 3800; time <= 4000; time += 100 )
    update( *pOwner, time );
  resolveHits();
  const auto firstHp = pFirstTarget->getHp();
  const auto nextSwing = rosters.at( 124 ).companions[ 0 ].nextSwing;
  if( !pCreated->isAutoattackOn() || firstHp >= 1000 || nextSwing <= 4100 )
    return false;
  pSecondTarget->hateListAdd( pOwner, 1 );
  pOwner->setTargetId( pSecondTarget->getId() );
  update( *pOwner, 4100 );
  if( pCreated->getTargetId() != pSecondTarget->getId() || pSecondTarget->getHp() != 1000 )
    return false;
  auto& eventsMgr = Common::Service< Manager::EventMgr >::ref();
  eventsMgr.eventStart( *pOwner, pOwner->getId(), 0x90001, Event::EventHandler::Talk, 0, 0 );
  eventsMgr.playScene( *pOwner, 0x90001, 1, CONDITION_CUTSCENE );
  const auto pausedAt = pCreated->getPos();
  update( *pOwner, 4200 );
  if( pCreated->isAutoattackOn() || Common::Util::distance( pausedAt, pCreated->getPos() ) > 0.01f ||
      handleCommand( *pOwner, "!conditions" ) )
    return false;
  Manager::DebugCommandMgr commands;
  char moveUp[] = "nudge 1 u";
  const auto height = pOwner->getPos().y;
  commands.execCommand( moveUp, *pOwner );
  if( pOwner->getPos().y != height )
    return false;
  pOwner->setGmRank( 90 );
  commands.execCommand( moveUp, *pOwner );
  const bool allowed = handleCommand( *pOwner, "!conditions" ) && pOwner->getPos().y == height + 1.f;
  pOwner->getPos().y = height;
  pOwner->setGmRank( 0 );
  commands.execCommand( moveUp, *pOwner );
  if( !allowed || pOwner->getPos().y != height )
    return false;
  Logger::info( "GM command rejection, explicit grant and revocation passed" );
  eventsMgr.handleReturnEventScene( *pOwner, 0x90001, 1, 0, 0, {} );
  update( *pOwner, nextSwing );
  resolveHits();
  if( !pCreated->isAutoattackOn() || pFirstTarget->getHp() != firstHp || pSecondTarget->getHp() >= 1000 )
    return false;
  Logger::info( "Companion cutscene pause and combat resume passed" );
  pFirstTarget->hateListClear();
  if( !pOwner->isInCombat() )
    return false;
  pSecondTarget->hateListClear();
  update( *pOwner, nextSwing + 100 );
  if( pOwner->isInCombat() || pCreated->isInCombat() || pCreated->getStance() != Common::Stance::Passive ||
      !pOwner->hasCondition( Common::PlayerCondition::OutOfCombat ) ||
      !pCreated->hasCondition( Common::PlayerCondition::OutOfCombat ) ||
      pCreated->isAutoattackOn() || pCreated->getTargetId() != Common::INVALID_GAME_OBJECT_ID64 )
    return false;
  Logger::info( "Party auto-attack target switching, cooldown and disengagement passed" );

  created[ 1 ] = { 6, 1, true, "Test Healer" };
  created[ 2 ] = { 1, 1, true, "Test Tank" };
  created[ 3 ] = { 7, 1, true, "Test Mage" };
  created[ 4 ] = { 26, 1, true, "Test Arcanist" };
  OfflineRoster::applyDefaults( created[ 1 ] );
  OfflineRoster::applyDefaults( created[ 2 ] );
  OfflineRoster::applyDefaults( created[ 3 ] );
  OfflineRoster::applyDefaults( created[ 4 ] );
  pOwner->setLevel( 2 ); // Cure unlocks at level 2.
  persist( partyFolder + "124.party", OfflineRoster::write( created ) );
  pOwner->setHp( 45 );
  // All casters are now level 2. A finishing target calls for Ruin instead of instant Bio.
  pSecondTarget->setHp( 190 );
  pSecondTarget->hateListAdd( pOwner, 1 );
  const auto castStart = nextSwing + 1000;
  update( *pOwner, castStart );
  auto& group = rosters.at( 124 ).companions;
  auto pHealer = group[ 1 ].pActor;
  auto pTank = group[ 2 ].pActor;
  if( !pHealer || !pTank || !pHealer->hasAction() || !pTank->hasAction() )
  {
    Logger::error( "Party cast start failed: healer {}, tank {}", pHealer && pHealer->hasAction(),
                   pTank && pTank->hasAction() );
    return false;
  }
  auto pHeal = pHealer->getCurrentAction();
  auto pGuard = pTank->getCurrentAction();
  auto pMage = group[ 3 ].pActor;
  auto pArcanist = group[ 4 ].pActor;
  if( !pMage || !pArcanist )
    return false;

  // Support starts immediately. Observe actual cast starts on each party update.
  uint64_t fireStart = 0;
  uint64_t ruinStart = 0;
  for( uint64_t time = castStart; time <= castStart + 300; time += 100 )
  {
    if( time > castStart )
      update( *pOwner, time );
    if( !fireStart && pMage->hasAction() )
      fireStart = time;
    if( !ruinStart && pArcanist->hasAction() )
      ruinStart = time;
  }
  if( !fireStart || !ruinStart || fireStart == ruinStart ||
      pMage->getCurrentAction()->getId() != 141 || pArcanist->getCurrentAction()->getId() != 163 )
    return false;
  Logger::info( "Offensive casts staggered by {} ms, Cure and Guard responded immediately",
                std::max( fireStart, ruinStart ) - std::min( fireStart, ruinStart ) );
  auto pFire = pMage->getCurrentAction();
  auto pRuin = pArcanist->getCurrentAction();
  const auto enemyHp = pSecondTarget->getHp();
  const auto healMp = pHealer->getMp();
  const auto castTime = std::max( pHeal->getCastTime(), pGuard->getCastTime() );
  const auto& cure = pHeal->getActionData()->data();
  Logger::info( "Cure cast {} ms, recast {} ms, guard cast {} ms", pHeal->getCastTime(),
                cure.RecastTime * 100, pGuard->getCastTime() );
  update( *pOwner, castStart + 400 );
  resolveHits();
  if( !castTime || !pHealer->hasCondition( Common::PlayerCondition::Casting ) || pHeal->getId() != 120 ||
      pHealer->getCurrentAction() != pHeal || pOwner->getHp() != 45 || group[ 2 ].shield ||
      pSecondTarget->getHp() != enemyHp ||
      pHealer->getMp() != healMp || group[ 1 ].recasts[ cure.RecastGroup ] != castStart + cure.RecastTime * 100 )
    return false;

  // Action::update uses the server clock, not the synthetic party tick.
  const auto healed = castStart + pHeal->getCastTime() + 120;
  std::this_thread::sleep_for( std::chrono::milliseconds( healed - castStart ) );
  update( *pOwner, healed );
  resolveHits();
  if( pOwner->getHp() <= 45 || pHealer->hasAction() ||
      pHealer->hasCondition( Common::PlayerCondition::Casting ) || pHealer->getMp() >= healMp )
  {
    Logger::error( "Party cast finish failed: owner HP {}, shield {}, healer MP {}/{}", pOwner->getHp(),
                   group[ 2 ].shield, pHealer->getMp(), healMp );
    return false;
  }
  pOwner->resetHp();
  // Stone must wait for Cure's shared recast even after the result has landed.
  const auto beforeRecast = castStart + cure.RecastTime * 100 - 50;
  update( *pOwner, beforeRecast );
  if( beforeRecast < group[ 1 ].nextAction || pHealer->hasAction() )
    return false;
  const auto finished = castStart + castTime + 120;
  std::this_thread::sleep_for( std::chrono::milliseconds( finished - healed ) );
  update( *pOwner, finished );
  resolveHits();
  if( !group[ 2 ].shield || pTank->hasAction() || !pTank->isAutoattackOn() ||
      pFire->getHitChara() != pSecondTarget || pRuin->getHitChara() != pSecondTarget ||
      pSecondTarget->getHp() >= enemyHp || !pSecondTarget->hateListHasActor( pMage ) ||
      !pSecondTarget->hateListHasActor( pArcanist ) ||
      !pHealer->hasAction() || pHealer->getCurrentAction()->getId() != 119 )
    return false;
  auto pStone = pHealer->getCurrentAction();
  // A clam can close between the companion starting Fire and its hit snapshot.
  Action::Action fire( pMage->getAsChara(), 141, 0 );
  fire.setTargetId( pSecondTarget->getId() );
  if( !fire.init() )
    return false;
  pSecondTarget->setFlag( Entity::Untargetable );
  fire.buildActionResults();
  pSecondTarget->removeFlag( Entity::Untargetable );
  if( fire.getHitChara() )
    return false;
  Logger::info( "Companion Fire safely missed a target that closed during the cast" );
  const auto beforeInterrupt = pHealer->getMp();
  pSecondTarget->hateListRemove( pOwner );
  update( *pOwner, finished + 600 );
  if( !pStone->isInterrupted() || pHealer->hasAction() || pHealer->getMp() != beforeInterrupt )
    return false;
  pSecondTarget->hateListAdd( pOwner, 1 );
  for( uint64_t time = finished + 4000; time <= finished + 4300; time += 100 )
    update( *pOwner, time );
  auto pRetry = pHealer->getCurrentAction();
  if( !pRetry || !dismissByName( *pOwner, pHealer->getName() ) || !pRetry->isInterrupted() || pHealer->hasAction() )
    return false;
  resolveHits();
  pSecondTarget->hateListClear();
  pFirstTarget->clearInRangeSet();
  pSecondTarget->clearInRangeSet();
  Logger::info( "Party cast wind-up, resources, guard, recast and interruption passed" );
  update( *pOwner, finished + 5000 );
  handleCommand( *pOwner, "!vparty gear 1" );
  handleCommand( *pOwner, "!vparty bag 1" );
  auto pRing = group[ 0 ].gear.getEquipped()->getItem( Common::Ring1 );
  auto pOtherRing = group[ 2 ].gear.getEquipped()->getItem( Common::Ring1 );
  if( !pRing || !pOtherRing || pRing->getUId() == pOtherRing->getUId() )
    return false;
  handleCommand( *pOwner, "!vparty equip 1 11 2" );
  if( group[ 0 ].gear.getEquipped()->getItem( Common::Ring2 ) != pRing ||
      group[ 2 ].gear.getEquipped()->getItem( Common::Ring1 ) != pOtherRing )
    return false;
  handleCommand( *pOwner, "!vparty equip 1 auto" );
  if( group[ 0 ].gear.getEquipped()->getItem( Common::Ring1 ) != pRing )
    return false;
  Logger::info( "Companion gear commands and inventory isolation passed" );
  // Launcher edits are preferences, never grants. Defer a pending ring swap
  // until combat ends, then check that a forged item ID cannot add gear.
  Common::OfflineGear::Choices requested;
  requested[ Common::Ring2 ] = { pRing->getId(), 0 };
  requested[ Common::Body ] = { 999999, 0 };
  const auto outfitPath = partyFolder + "124-0.gear-5.outfit";
  auto pBody = group[ 0 ].gear.getEquipped()->getItem( Common::Body );
  pSecondTarget->hateListAdd( pOwner, 1 );
  persist( outfitPath, Common::OfflineGear::write( requested ) );
  update( *pOwner, finished + 5700 );
  if( group[ 0 ].gear.getEquipped()->getItem( Common::Ring1 ) != pRing )
    return false;
  pSecondTarget->hateListRemove( pOwner );
  update( *pOwner, finished + 6400 );
  update( *pOwner, finished + 7100 );
  if( group[ 0 ].gear.getEquipped()->getItem( Common::Ring2 ) != pRing ||
      group[ 0 ].gear.getEquipped()->getItem( Common::Body ) != pBody )
    return false;
  Logger::info( "Launcher gear edits, combat deferral and ownership validation passed" );
  logout( *pOwner );

  // Register a real hostile BNpc so Player::getHateList resolves the same
  // territory entry for attack, healing enmity and dismissal.
  pOwner->m_characterId = 125;
  pOwner->setLevel( 20 );
  pOwner->resetHp();
  OfflineRoster::Lineup combat{};
  combat[ 0 ] = { 1, 1, true, "Combat Tank" };
  combat[ 1 ] = { 6, 1, true, "Combat Healer" };
  OfflineRoster::applyDefaults( combat[ 0 ] );
  OfflineRoster::applyDefaults( combat[ 1 ] );
  combat[ 1 ].rules[ 1 ] = { OfflineRoster::Always, OfflineRoster::Wait };
  persist( partyFolder + "125.party", OfflineRoster::write( combat ) );
  if( !loginAndCall( *pOwner, 10000 ) )
    return false;
  auto pDefender = find( FIRST_COMPANION_ID );
  auto pMedic = find( FIRST_COMPANION_ID + 1 );
  if( !pDefender || !pMedic || pOwner->lookupTargetById( pDefender->getId() ) != pDefender )
    return false;

  auto pInfo = std::make_shared< Common::BNpcCacheEntry >();
  for( uint32_t id = 1; id < 100; ++id )
  {
    auto pBase = exd.getRow< Excel::BNpcBase >( id );
    if( pBase && pBase->data().Battalion != Common::Friendly )
    {
      pInfo->BaseId = id;
      break;
    }
  }
  constexpr uint32_t enemyId = 0x4ffffffe;
  if( !pInfo->BaseId || pZone->getActiveBNpcByEntityId( enemyId ) )
    return false;
  pInfo->Level = 20;
  pInfo->x = start.x;
  pInfo->y = start.y;
  pInfo->z = start.z;
  auto pHostile = std::make_shared< Entity::BNpc >( enemyId, pInfo, *pZone, 10000, Common::Enemy );
  pHostile->createSubActors( { "First", "Second" } );
  pZone->pushActor( pHostile );
  if( !testSubActors( *pHostile, *pOwner ) )
    return false;
  pOwner->addInRangeActor( pHostile );
  pHostile->addInRangeActor( pOwner );
  pHostile->setOwner( pExtra );
  if( pHostile->getFirstAttack().type != 1 || pHostile->getFirstAttack().id != pExtra->getId() )
    return false;
  pHostile->setOwner( nullptr );

  // The monster notices the owner, but the tank lands the first hit.
  pHostile->hateListAdd( pOwner, 1 );
  pHostile->onActionHostile( pDefender, 2 );
  static_assert( offsetof( FFXIVIpcFirstAttack, Id ) == 0x08 );
  static_assert( offsetof( FFXIVIpcPlayerSpawn, FirstAttackType ) == 0x7F );
  static_assert( offsetof( FFXIVIpcPlayerSpawn, FirstAttackId ) == 0x80 );
  // An ordinary tagged enemy retains its Create fields without a quest replay.
  unsigned spawnMessages = 0;
  sendNpcSpawn( *pHostile, *pOwner, [&]( auto ) { ++spawnMessages; } );
  if( spawnMessages != 1 )
    return false;
  NpcSpawnPacket claimed( *pHostile, *pOwner );
  if( claimed.data().Flag != pHostile->getDisplayFlags() ||
      claimed.data().FirstAttackType != 2 || claimed.data().FirstAttackId != pOwner->getPartyId() ||
      pHostile->hateListGetHighest() != pDefender )
    return false;
  pHostile->hateListRemove( pDefender );
  if( pHostile->getFirstAttack().type != 2 || pHostile->getFirstAttack().id != pOwner->getPartyId() )
    return false;
  pHostile->hateListRemove( pOwner );
  if( pHostile->getFirstAttack().type || pHostile->getFirstAttack().id )
    return false;
  // The actual offline party's tank hits first. Its enmity must not
  // replace the quest owner or change the party seen by the client.
  auto ambush = std::make_shared< Entity::BNpc >( enemyId - 1, pInfo, *pZone, 10000, Common::Enemy );
  ambush->setQuestOwner( *pOwner );
  ambush->setDirectorId( 67217 );
  ambush->setQuestTriggerId( 5854746 );
  ambush->setDisplayFlags( 0x20 );
  auto owned = [&] {
    NpcSpawnPacket packet( *ambush, *pOwner );
    return packet.data().Flag == 0x23 && packet.data().OwnerId == pOwner->getId() &&
           packet.data().FirstAttackType == 2 && packet.data().FirstAttackId == pOwner->getPartyId();
  };
  pZone->pushActor( ambush );
  pOwner->addInRangeActor( ambush );
  ambush->addInRangeActor( pOwner );
  if( !owned() )
    return false;
  ambush->hateListAdd( pOwner, 1 );
  ambush->aggro( pOwner );
  ambush->onActionHostile( pDefender, 2 );
  if( ambush->hateListGetHighest() != pDefender || !owned() )
    return false;
  ambush->onActionHostile( pOwner, 4 );
  if( ambush->hateListGetHighest() != pOwner || !owned() )
    return false;
  ambush->setHp( 0 );
  NpcSpawnPacket dead( *ambush, *pOwner );
  if( dead.data().Flag != 0x20 )
    return false;
  ambush->hateListClear();
  pZone->removeActor( ambush );
  Logger::info( "Quest display flags and companion tank first hit passed" );
  Logger::info( "Companion party claim, spawn and release passed" );
  pOwner->setTargetId( enemyId );
  pHostile->aggro( pOwner );
  update( *pOwner, 10100 );
  resolveHits();
  if( pHostile->hateListGetHighest() != pDefender || pHostile->getTargetId() != pDefender->getId() ||
      pDefender->getLastComboActionId() != 9 )
  {
    Logger::error( "Tank opener failed, target {}, combo {}, HP {}", pHostile->getTargetId(),
                   pDefender->getLastComboActionId(), pHostile->getHp() );
    return false;
  }
  update( *pOwner, 12800 );
  resolveHits();
  if( pDefender->getLastComboActionId() != 11 )
    return false;
  const auto fullHp = pDefender->getHp();
  pHostile->setLastAttack( 0 );
  pHostile->autoAttack( pHostile->hateListGetHighest() );
  resolveHits();
  if( pDefender->getHp() >= fullHp || pOwner->getHp() != pOwner->getMaxHp() )
    return false;
  Logger::info( "Tank combo, enmity transfer and BNpc auto-attack passed" );

  std::vector< Entity::BNpcPtr > pack;
  for( uint32_t i = 1; i <= 3; ++i )
  {
    auto pAdd = std::make_shared< Entity::BNpc >( enemyId - i, pInfo, *pZone, 10000, Common::Enemy );
    pZone->pushActor( pAdd );
    pOwner->addInRangeActor( pAdd );
    pAdd->addInRangeActor( pOwner );
    if( i < 3 )
      pAdd->onActionHostile( pOwner, 1 );
    pack.push_back( pAdd );
  }
  pDefender->setLevel( 50 );
  uint64_t areaTarget = enemyId;
  const auto area = CompanionCombat::selectAreaAttack( *pDefender, *pHostile, {}, 0, areaTarget );
  if( area != 23 || areaTarget != pDefender->getId() )
  {
    Logger::error( "Tank did not select Circle of Scorn for three engaged targets" );
    return false;
  }
  Common::Service< Manager::ActionMgr >::ref().handleTargetedAction( *pDefender, area, areaTarget, 0 );
  resolveHits();
  pDefender->setLevel( 20 );
  if( pack[ 0 ]->getHp() >= 10000 || pack[ 1 ]->getHp() >= 10000 || pack[ 2 ]->getHp() != 10000 )
    return false;
  // The neutral enemy was spared by Circle of Scorn. It can still be a
  // scripted hostile emitter when bound to the same encounter.
  auto emitter = pack[ 2 ];
  emitter->setBoundEncounterId( 712 );
  pOwner->setBoundEncounterId( 712 );
  if( !emitter->getActionTargets( true, false ).count( pMedic ) || !emitter->canResolveAction( *pMedic ) )
    return false;
  pOwner->setBoundEncounterId( 0 );
  emitter->setBoundEncounterId( 0 );
  if( pMedic->getBoundEncounterId() || emitter->canResolveAction( *pMedic ) )
    return false;
  emitter->hateListAdd( pDefender, 1 );
  if( !emitter->getActionTargets( true, false ).count( pMedic ) || !emitter->canResolveAction( *pMedic ) )
    return false;
  Logger::info( "Encounter helper and companion-only enemy hate passed" );
  for( const auto& pAdd : pack )
  {
    pAdd->hateListClear();
    pAdd->clearInRangeSet();
    pZone->removeActor( pAdd );
  }
  Logger::info( "Companion area attack hit the engaged pack and spared the neutral enemy" );

  const auto tankPosition = pDefender->getPos();
  const auto medicPosition = pMedic->getPos();
  const auto tankHp = pDefender->getHp();
  const auto medicHp = pMedic->getHp();
  auto& actionMgr = Common::Service< Manager::ActionMgr >::ref();
  actionMgr.handleTargetedAction( *pHostile, 454, enemyId, 0 );// Vulcan Burst
  if( auto pBurst = pHostile->getCurrentAction() )
  {
    std::this_thread::sleep_for( std::chrono::milliseconds( pBurst->getCastTime() + 100 ) );
    pHostile->Chara::update( Common::Util::getTimeMs() );
  }
  resolveHits();
  if( pDefender->getHp() >= tankHp || pMedic->getHp() >= medicHp || pOwner->getHp() >= pOwner->getMaxHp() )
  {
    Logger::error( "Vulcan Burst failed, leader HP {}, tank {}/{}, healer {}/{}", pOwner->getHp(),
                   pDefender->getHp(), tankHp, pMedic->getHp(), medicHp );
    return false;
  }
  if( Common::Util::distance( tankPosition, pDefender->getPos() ) < 0.1f &&
      Common::Util::distance( medicPosition, pMedic->getPos() ) < 0.1f )
  {
    Logger::error( "Vulcan Burst failed to displace the party" );
    return false;
  }
  Logger::info( "BNpc area damage and companion knockback passed" );
  // Regroup after the knockback so the Medica fixture is within its actual radius.
  displace( *pDefender, tankPosition );
  displace( *pMedic, medicPosition );
  // An enemy can hit immediately after lockout, before the next party tick.
  // The healer is outside Wheel of Suffering's eight-yalm radius.
  {
    const auto ownerHp = pOwner->getHp();
    const auto defenderHp = pDefender->getHp();
    const auto healerHp = pMedic->getHp();
    const auto origin = pHostile->getPos();
    pDefender->setPos( origin + Common::Vector3{ 2.f, 0.f, 0.f }, false );
    pMedic->setPos( origin + Common::Vector3{ 14.f, 0.f, 0.f }, false );
    pHostile->setBoundEncounterId( 711 );
    pOwner->setBoundEncounterId( 711 );
    if( !actionMgr.handleTargetedAction( *pHostile, 1154, enemyId, 0, 60 ) )
      return false;
    resolveHits();
    if( pOwner->getHp() >= ownerHp || pDefender->getHp() >= defenderHp || pMedic->getHp() != healerHp )
    {
      Logger::error( "Immediate enemy circle damage owner {}, tank {}, distant healer {}", ownerHp - pOwner->getHp(),
                     defenderHp - pDefender->getHp(), healerHp - pMedic->getHp() );
      return false;
    }
    // Give the same circle a cast bar. Swap two companions during the
    // animation gap, once with a victim and once with everyone outside.
    {
      SimulationClock::Scope clock( Common::Util::getTimeMs() );
      const auto original = pHostile->getPos();
      const auto center = original + Common::Vector3{ 24.f, 0.f, 0.f };
      pHostile->setPos( center, false );
      for( const bool inside : { true, false } )
      {
        pDefender->Chara::setPos( inside ? center : original, false );
        pMedic->Chara::setPos( original, false );
        auto cast = Action::make_Action( pHostile, 1154, 0 );
        cast->setTargetId( enemyId );
        cast->setPos( center );
        if( !cast->init( 60 ) )
          return false;
        cast->setCastTime( 2000 );
        pHostile->setCurrentAction( cast );
        cast->start();
        clock.advance( cast->getDisplayedCastTime() );
        pHostile->processActions();
        if( !pHostile->hasAction() || !cast->getHitCharas().empty() )
          return false;
        pDefender->Chara::setPos( original, false );
        pMedic->Chara::setPos( center, false );
        clock.advance( 301 );
        pHostile->processActions();
        resolveHits();
        const auto& hits = cast->getHitCharas();
        if( cast->isInterrupted() || pHostile->hasAction() || hits.size() != ( inside ? 1u : 0u ) ||
            ( inside && hits.front() != pDefender ) || pMedic->getHp() != healerHp )
        {
          Logger::error( "Telegraph expected {} targets, got {}", inside ? 1 : 0, hits.size() );
          return false;
        }
      }
      pHostile->setPos( original, false );
      Logger::info( "Telegraph end fixed companion hits, late entries and empty circles passed" );
    }
    pHostile->setBoundEncounterId( 712 );
    if( pHostile->getActionTargets( true, false ).count( pDefender ) || pHostile->canResolveAction( *pDefender ) )
      return false;
    pHostile->setBoundEncounterId( 0 );
    pOwner->setBoundEncounterId( 0 );
    pDefender->setPos( tankPosition, false );
    pMedic->setPos( medicPosition, false );
    pOwner->setHp( ownerHp );
    pDefender->setHp( defenderHp );
    Logger::info( "Immediate enemy circle, outside radius and unrelated encounter passed" );
  }
  if( !testFieldProfiles( *pZone ) || !testEnemySkills( pHostile, pOwner, pDefender ) )
    return false;
  pOwner->resetHp();
  pMedic->resetHp();

  pDefender->setHp( fullHp / 3 );
  update( *pOwner, 13000 );
  auto pCure = pMedic->getCurrentAction();
  if( !pCure || pCure->getId() != 120 || pCure->getTargetId() != pDefender->getId() )
    return false;
  std::this_thread::sleep_for( std::chrono::milliseconds( pCure->getCastTime() + 100 ) );
  update( *pOwner, 15000 );
  resolveHits();
  if( pDefender->getHp() <= fullHp / 3 || !pHostile->hateListHasActor( pMedic ) )
    return false;
  Logger::info( "Companion Cure targeting and healing enmity passed" );

  pDefender->setHp( fullHp / 4 );
  pMedic->setHp( pMedic->getMaxHp() / 3 );
  update( *pOwner, 16000 );
  auto pMedica = pMedic->getCurrentAction();
  if( !pMedica || pMedica->getId() != 124 )
  {
    Logger::error( "Expected Medica, got {} at distance {}", pMedica ? pMedica->getId() : 0,
                   Common::Util::distance( pMedic->getPos(), pDefender->getPos() ) );
    return false;
  }
  std::this_thread::sleep_for( std::chrono::milliseconds( pMedica->getCastTime() + 100 ) );
  update( *pOwner, 19000 );
  resolveHits();
  if( pDefender->getHp() <= fullHp / 4 || pMedic->getHp() <= pMedic->getMaxHp() / 3 ||
      pMedica->getHitCharas().size() != 3 )
    return false;
  Logger::info( "Medica party snapshot and multi-target healing passed" );

  const auto& effects = Action::ActionLut::getEntry( 137 ).statuses.target;
  if( effects.empty() )
    return false;
  const auto& regen = effects.front();
  pDefender->addStatusEffect( StatusEffect::make_StatusEffect( regen.id, pMedic, pDefender, regen.duration,
                                                              regen.modifiers, regen.flag, 3000 ) );
  pDefender->setHp( fullHp / 4 );
  const auto beforeRegen = pHostile->hateListGetValue( pMedic );
  auto pRegenEffect = pDefender->getStatusEffectById( regen.id );
  if( !pRegenEffect )
    return false;
  pRegenEffect->setLastTick( Common::Util::getTimeMs() - 3000 );
  pDefender->updateStatusEffects();
  if( pDefender->getHp() <= fullHp / 4 || pHostile->hateListGetValue( pMedic ) <= beforeRegen )
  {
    Logger::error( "Regen tick failed to apply healing and caster enmity" );
    return false;
  }
  pDefender->removeSingleStatusEffectById( regen.id );

  pHostile->setLastAttack( 0 );
  pHostile->autoAttack( pDefender );
  const auto hpBeforeDismiss = pDefender->getHp();
  if( !dismissByName( *pOwner, pDefender->getName() ) )
    return false;
  if( pHostile->hateListHasActor( pDefender ) || pOwner->lookupTargetById( pDefender->getId() ) ||
      pHostile->getTargetId() == pDefender->getId() )
    return false;
  pOwner->setTargetId( Common::INVALID_GAME_OBJECT_ID64 );
  handleCommand( *pOwner, "!vparty call 1" );
  update( *pOwner, 19100 );
  auto pReplacement = find( FIRST_COMPANION_ID );
  resolveHits();
  if( !pReplacement || pReplacement == pDefender || pDefender->getHp() != hpBeforeDismiss ||
      pReplacement->getHp() != pReplacement->getMaxHp() )
    return false;
  pHostile->onActionHostile( pReplacement, 10000 );
  pReplacement->setHp( 1 );
  pHostile->setLastAttack( 0 );
  pHostile->autoAttack( pReplacement );
  resolveHits();
  pOwner->setLevel( 19 );
  update( *pOwner, 19200 );
  if( pReplacement->isAlive() || pReplacement->getStatus() != Common::ActorStatus::Dead ||
      pHostile->hateListHasActor( pReplacement ) || pMedic->hasAction() || pReplacement->isAutoattackOn() )
    return false;
  Logger::info( "Companion slot reuse, KO and level sync passed" );

  World::Util::ActorFilterBox line( { 1.f, 0.f, 2.f }, { 1.f, 0.f, 0.f }, 4.f, 8.f );
  World::Util::ActorFilterCone cone( {}, { -1.f, 0.f, 0.01f }, -0.5f, 0.5f );
  if( !line.contains( { 7.f, 1.f, 3.f } ) || line.contains( { 7.f, 1.f, 5.f } ) ||
      line.contains( { 0.f, 0.f, 2.f } ) || !cone.contains( { -3.f, 0.f, -0.1f } ) ||
      cone.contains( { 3.f, 0.f, 0.f } ) )
    return false;
  Logger::info( "Oriented line and cone wraparound checks passed" );

  pOwner->setLevel( 28 );
  pOwner->resetHp();
  // Exercise the long cast and evasion path with Swiftcast on cooldown.
  const auto swiftGroup = exd.getRow< Excel::Action >( 150 )->data().RecastGroup;
  rosters.at( 125 ).companions[ 1 ].recasts[ swiftGroup ] = 80000;
  update( *pOwner, 20000 );
  auto pRaise = pMedic->getCurrentAction();
  const auto raiseMs = Math::CalcStats::actionTimeMs( *pMedic, Common::ActionCategory::Spell, 8000 );
  if( !pRaise || pRaise->getId() != Action::Resurrection::Raise || pRaise->getCastTime() != raiseMs ||
      pRaise->getTargetId() != pReplacement->getId() || pReplacement->isAlive() )
  {
    Action::Action probe( pMedic, Action::Resurrection::Raise, 0 );
    probe.setTargetId( pReplacement->getId() );
    const bool initialized = probe.init();
    Logger::error( "Raise did not start at level {}, MP {}, cast {}, spell {}, eligible {}, resolved {}, precheck {}",
                   pMedic->getLevel(), pMedic->getMp(), pRaise ? pRaise->getId() : 0,
                   Action::Resurrection::getSpell( *pMedic ), Action::Resurrection::canTarget( *pMedic, *pReplacement ),
                   probe.getTargetChara() == pReplacement, initialized && probe.preCheck() );
    return false;
  }
  // Start full so passive regeneration cannot mask the cost of an interrupted cast.
  pMedic->resetMp();
  const auto initialMp = pMedic->getMp();
  auto pEruptionA = pHostile->getSubActor( "First" );
  auto pEruptionB = pHostile->getSubActor( "Second" );
  const auto previous = pMedic->getPos();
  auto adjacent = previous;
  adjacent.x += 4.f;
  if( !actionMgr.handleSubActorAction( *pHostile, *pEruptionA, 733, enemyId, previous ) ||
      !actionMgr.handleSubActorAction( *pHostile, *pEruptionB, 733, enemyId, adjacent ) )
    return false;
  for( uint64_t time = 20100; time <= 22400; time += 100 )
    update( *pOwner, time );
  if( !pRaise->isInterrupted() || pMedic->getMp() != initialMp || pReplacement->isAlive() ||
      pEruptionA->pAction->coversPosition( pMedic->getPos() ) || pEruptionB->pAction->coversPosition( pMedic->getPos() ) )
  {
    Logger::error( "Companion evasion failed, interrupted {}, moved {}, MP {}/{}", pRaise->isInterrupted(),
                   Common::Util::distance( previous, pMedic->getPos() ), pMedic->getMp(), initialMp );
    return false;
  }
  pHostile->cancelSubActors();
  Logger::info( "Companion interrupted Raise and escaped overlapping Eruptions on the navmesh" );
  update( *pOwner, 22600 );
  pRaise = pMedic->getCurrentAction();
  if( !pRaise || pRaise->getId() != Action::Resurrection::Raise )
    return false;
  pRaise->execute();
  pMedic->setCurrentAction( nullptr );
  if( pReplacement->isAlive() || pMedic->getMp() >= initialMp )
    return false;
  resolveHits();
  if( !pReplacement->isAlive() || pReplacement->getStatus() != Common::ActorStatus::Idle ||
      pReplacement->getHp() != pReplacement->getMaxHp() / 4 ||
      !pReplacement->hasStatusEffect( Action::Resurrection::Weakness ) ||
      Action::Resurrection::accept( *pReplacement ) )
    return false;
  Logger::info( "Companion Raise level, recast, deferred revival and weakness passed" );

  pReplacement->resetHp();
  pMedic->resetMp();
  // Exercise an instant spell through the same status and integrity path as a player.
  pMedic->setTargetId( enemyId );
  actionMgr.handleTargetedAction( *pMedic, 121, enemyId, 0 );
  resolveHits();
  if( CompanionCombat::needsRefresh( *pHostile, pMedic->getId(), 143 ) ||
      !CompanionCombat::needsRefresh( *pHostile, pReplacement->getId(), 143 ) ||
      CompanionCombat::selectAttack( *pMedic, *pHostile, {}, 0 ) == 121 )
  {
    Logger::error( "Aero failed to advance the companion rotation" );
    return false;
  }
  const auto beforeAero = pHostile->getHp();
  const auto beforeHate = pHostile->hateListGetValue( pMedic );
  auto pAeroEffect = pHostile->getStatusEffectById( 143 );
  if( !pAeroEffect )
    return false;
  pAeroEffect->setLastTick( Common::Util::getTimeMs() - 3000 );
  pHostile->updateStatusEffects();
  if( pHostile->getHp() >= beforeAero || pHostile->hateListGetValue( pMedic ) <= beforeHate )
  {
    Logger::error( "Aero tick failed to apply damage and caster enmity" );
    return false;
  }
  pHostile->removeSingleStatusEffectById( 143 );
  Logger::info( "Companion rotation recognized a caster-specific damage-over-time effect" );

  // Adding a status recalculates stats, so the simulated owner needs a real equipment container.
  CompanionGear ownerGear;
  if( !ownerGear.load( partyFolder + "owner-gear", 125, 0 ) )
    return false;
  pOwner->m_customize[ Common::CharaLook::Race ] = 1;
  pOwner->m_customize[ Common::CharaLook::Gender ] = 0;
  pOwner->m_customize[ Common::CharaLook::Tribe ] = 1;
  // Earlier damage can leave the leader marked dead even after resetHp().
  // Start this independent knockout alive so die() performs the full transition.
  pOwner->setStatus( Common::ActorStatus::Idle );
  refreshStats( *pOwner, ownerGear );
  // Isolate leader rescue from the earlier area damage and level sync.
  // The healer prioritizes critically wounded survivors over Raise.
  pMedic->resetHp();
  pReplacement->resetHp();
  pOwner->die();
  if( pOwner->isAlive() || pOwner->getStatus() != Common::ActorStatus::Dead ||
      Action::Resurrection::accept( *pOwner ) )
    return false;
  Logger::info( "Leader rescue eligibility before update: {}, range {}, spell {}, dead {}, pending {}, between areas {}, level {}",
                Action::Resurrection::canTarget( *pMedic, *pOwner ), Common::Util::distance( pMedic->getPos(), pOwner->getPos() ),
                Action::Resurrection::getSpell( *pMedic ), pOwner->getStatus() == Common::ActorStatus::Dead,
                pOwner->hasStatusEffect( Action::Resurrection::PendingRaise ),
                pOwner->hasCondition( Common::PlayerCondition::BetweenAreas ), pMedic->getEffectiveLevel() );
  update( *pOwner, 26000 );
  auto pRescue = pMedic->getCurrentAction();
  if( !pRescue || pRescue->getId() != Action::Resurrection::Raise || pRescue->getTargetId() != pOwner->getId() )
  {
    Logger::error( "Leader rescue after update: range {}, spell {}, dead {}, alive {}, pending {}, between areas {}, level {}, same zone {}, same encounter {}",
                   Common::Util::distance( pMedic->getPos(), pOwner->getPos() ), Action::Resurrection::getSpell( *pMedic ),
                   pOwner->getStatus() == Common::ActorStatus::Dead, pOwner->isAlive(),
                   pOwner->hasStatusEffect( Action::Resurrection::PendingRaise ),
                   pOwner->hasCondition( Common::PlayerCondition::BetweenAreas ), pMedic->getEffectiveLevel(),
                   pMedic->getTerritoryId() == pOwner->getTerritoryId(), pMedic->getBoundEncounterId() == pOwner->getBoundEncounterId() );
    Logger::error( "No raise for KO leader, cast {}, healer HP {}/{}, tank HP {}/{}, MP {}, eligible {}",
                   pRescue ? pRescue->getId() : 0, pMedic->getHp(), pMedic->getMaxHp(),
                   pReplacement->getHp(), pReplacement->getMaxHp(), pMedic->getMp(),
                   Action::Resurrection::canTarget( *pMedic, *pOwner ) );
    return false;
  }
  pRescue->execute();
  pMedic->setCurrentAction( nullptr );
  resolveHits();
  if( pOwner->isAlive() || !pOwner->hasStatusEffect( Action::Resurrection::PendingRaise ) ||
      !handleCommand( *pOwner, "!vparty raise" ) || !pOwner->isAlive() || Action::Resurrection::accept( *pOwner ) )
    return false;
  pOwner->removeSingleStatusEffectById( Action::Resurrection::Weakness );
  Logger::info( "Companion rescue of KO leader and single-use raise offer passed" );
  {
    const auto original = pOwner->getClass();
    const auto savedHp = pOwner->getHp();
    const auto savedMp = pOwner->getMp();
    pOwner->setClassJob( Common::ClassJob::Ninja );
    const auto oldLevel = pOwner->getLevel();
    const auto oldSync = pOwner->getLevelSync();
    pOwner->setLevelSync( 0 );
    pOwner->setLevel( 60 );
    pOwner->calculateStats();
    const auto support = [&]( uint32_t id ) {
      const auto accepted = actionMgr.handleTargetedAction( *pOwner, id, pMedic->getId(), 0 );
      resolveHits();
      return accepted;
    };
    const auto oldTp = pMedic->getTp();
    pMedic->setTp( 500 );
    if( !support( 2249 ) || !pMedic->hasStatusEffect( 495 ) || !support( 3565 ) ||
        !pMedic->hasStatusEffect( 789 ) || !support( 3564 ) || !pMedic->hasStatusEffect( 787 ) ||
        !pOwner->hasStatusEffect( 788 ) || support( 3564 ) )
    {
      Logger::error( "Party support targeting failed for Goad {}, Smoke Screen {}, Silhouette {}, Shadewalker {}",
        pMedic->hasStatusEffect( 495 ), pMedic->hasStatusEffect( 789 ), pMedic->hasStatusEffect( 787 ), pOwner->hasStatusEffect( 788 ) );
      return false;
    }
    pMedic->getStatusEffectById( 495 )->onTick();
    const auto ownerHate = pHostile->hateListGetValue( pOwner );
    const auto medicHate = pHostile->hateListGetValue( pMedic );
    pHostile->onActionHostile( pOwner, 100 );
    if( pMedic->getTp() != 530 || Math::CalcStats::calcAggro( *pMedic, 100, 1.f ) != 50 ||
        pHostile->hateListGetValue( pOwner ) != ownerHate + 20 ||
        pHostile->hateListGetValue( pMedic ) != medicHate + 80 )
    {
      Logger::error( "Ninja support regression, TP {}, Smoke {}, hate gained {} / {}", pMedic->getTp(),
        Math::CalcStats::calcAggro( *pMedic, 100, 1.f ), pHostile->hateListGetValue( pOwner ) - ownerHate,
        pHostile->hateListGetValue( pMedic ) - medicHate );
      return false;
    }
    pMedic->removeStatusEffectById( { 495, 787, 789 } );
    pMedic->setTp( oldTp );
    pOwner->setLevel( oldLevel );
    pOwner->setClassJob( original );
    pOwner->setLevelSync( oldSync );
    pOwner->calculateStats();
    pOwner->setHp( savedHp );
    pOwner->setMp( savedMp );
    Logger::info( "Party Goad recovery, Smoke Screen and Shadewalker hate split passed" );
  }
  logout( *pOwner );
  if( pHostile->getHateList().size() != 1 || pHostile->hateListGetHighest() != pOwner )
    return false;
  if( !testActionRules( *pOwner, *pHostile ) )
    return false;
  // A separate enemy lets us resolve lethal damage without killing the shared fixture.
  {
    auto victim = std::make_shared< Entity::BNpc >( 0x4fffffea, pInfo, *pZone, 1000, Common::Enemy );
    auto actor = victim->getAsChara();
    auto source = pOwner->getAsChara();
    const auto oldHp = pOwner->getHp();
    pOwner->setHp( 1 );
    victim->setHp( 10 );
    const auto strike = [&] {
      Action::ActionResultBuilder builder( source, 36, 1.f, 0, 0 );
      builder.damage( source, actor, 6, Common::TypeDamageHp );
      builder.sendActionResults( { actor } );
      resolveHits();
    };
    strike();
    if( !victim->isAlive() || pOwner->getHp() != 1 ) return false;
    strike();
    if( victim->isAlive() || pOwner->getHp() != 1 + pOwner->getMaxHp() / 5 ) return false;
    pOwner->setHp( oldHp );
    Logger::info( "Mercy Stroke restored HP only on the killing blow" );
  }
  pHostile->hateListClear();
  // Go through the same StateCombat path as a field spawn. Keep the sprite outside
  // melee reach to catch a regression to the old inReach-only decision point.
  {
    auto info = std::make_shared< Common::BNpcCacheEntry >();
    info->instanceId = 1411042;
    info->NameId = 56;
    info->BaseId = 59;
    info->Level = 5;
    info->x = pOwner->getPos().x + 7.f;
    info->y = pOwner->getPos().y;
    info->z = pOwner->getPos().z;
    auto sprite = std::make_shared< Entity::BNpc >( 0x4ffffff7, info, *pZone, 500, Common::Enemy );
    pZone->pushActor( sprite );
    sprite->addInRangeActor( pOwner );
    pOwner->addInRangeActor( sprite );
    Entity::GameObjectPtr actor = sprite;
    AI::Fsm::StateCombat state;
    sprite->hateListAdd( pOwner, 1 );
    state.onEnter( actor );
    sprite->setTriggerOwnerId( pOwner->getId() );
    state.onUpdate( actor, 1000 );
    state.onUpdate( actor, 3000 );
    if( sprite->hasAction() )
      return false;
    sprite->setTriggerOwnerId( 0 );
    state.onUpdate( actor, 3500 );
    auto cast = sprite->getCurrentAction();
    if( !cast || cast->getId() != 971 || cast->getTargetId() != pOwner->getId() )
    {
      Logger::error( "Ordinary water sprite did not begin its ranged cast in territory {}", pZone->getTerritoryTypeId() );
      return false;
    }
    state.onExit( actor );
    if( !cast->isInterrupted() )
      return false;
    sprite->setCurrentAction( nullptr );
    pZone->removeActor( sprite );
    Logger::info( "Ranged field cast, quest ownership exclusion and disengage cancellation passed" );
  }

  // Two tanks should make separate decisions even when the owner targets a different enemy.
  pOwner->m_characterId = 126;
  pOwner->setClassJob( Common::ClassJob::Gladiator );
  pOwner->setLevel( 25 );
  pOwner->resetHp();
  // Recover the second add with a borrowed Provoke alongside a native one.
  combat[ 2 ] = { 21, 1, true, "Second Tank" };
  OfflineRoster::applyDefaults( combat[ 2 ] );
  persist( partyFolder + "126.party", OfflineRoster::write( combat ) );
  if( !loginAndCall( *pOwner, 30000 ) )
    return false;
  auto& defenders = rosters.at( 126 ).companions;
  auto mainTank = defenders[ 0 ].pActor;
  auto healer = defenders[ 1 ].pActor;
  auto offTank = defenders[ 2 ].pActor;
  if( !mainTank || !healer || !offTank || !CompanionCombat::borrowedReady( *offTank, 18, {}, 0 ) )
    return false;
  pHostile->resetHp();
  pHostile->onActionHostile( pOwner, 500 );
  pOwner->setTargetId( enemyId );
  const auto provokeGroup = exd.getRow< Excel::Action >( 18 )->data().RecastGroup;
  update( *pOwner, 30100 );
  resolveHits();
  if( pHostile->hateListGetHighest() != pOwner || defenders[ 0 ].recasts.count( provokeGroup ) ||
      defenders[ 2 ].recasts.count( provokeGroup ) )
    return false;
  auto makeAdd = [&]( uint32_t id ) {
    auto add = std::make_shared< Entity::BNpc >( id, pInfo, *pZone, 10000, Common::Enemy );
    pZone->pushActor( add );
    pOwner->addInRangeActor( add );
    add->addInRangeActor( pOwner );
    add->onActionHostile( pOwner, 1 );
    add->onActionHostile( healer, 500 );
    return add;
  };
  auto left = makeAdd( enemyId - 5 );
  auto right = makeAdd( enemyId - 4 );
  // Madison and other phase bosses can be attacked but cannot die yet.
  left->setInvincibilityType( Common::InvincibilityStayAlive );
  left->hateListAdd( mainTank, 100 );
  update( *pOwner, 30900 );
  if( left->hateListGetHighest() != mainTank || left->hateListGetValue( mainTank ) != 501 ||
      right->hateListGetHighest() != offTank || left->getTargetId() != mainTank->getId() ||
      right->getTargetId() != offTank->getId() || pHostile->hateListGetHighest() != pOwner ||
      defenders[ 0 ].recasts[ provokeGroup ] <= 30900 || defenders[ 2 ].recasts[ provokeGroup ] <= 30900 )
  {
    Logger::error( "Tank split failed, targets {} / {}, enmity {} / {}, recasts {} / {}", left->getTargetId(),
                   right->getTargetId(), left->hateListGetValue( mainTank ), right->hateListGetValue( offTank ),
                   defenders[ 0 ].recasts[ provokeGroup ], defenders[ 2 ].recasts[ provokeGroup ] );
    return false;
  }
  auto ranking = makeHateList( pOwner->getId(), left.get() );
  const auto& ranks = ranking->data();
  if( ranks.Count != 3 || ranks.List[ 0 ].Id != mainTank->getId() || ranks.List[ 0 ].Value != 501 ||
      ranks.List[ 1 ].Id != healer->getId() || ranks.List[ 1 ].Value != 500 || ranks.List[ 2 ].Id != pOwner->getId() ||
      makeHateList( pOwner->getId(), nullptr )->data().Count )
    return false;
  const auto ownerHate = static_cast< int32_t >( left->hateListGetValue( pOwner ) );
  left->hateListUpdate( pOwner, -ownerHate );
  const auto zero = makeHateList( pOwner->getId(), left.get() );
  if( zero->data().Count != 3 || zero->data().List[ 2 ].Id != pOwner->getId() ||
      zero->data().List[ 2 ].Value || left->hateListGetHighest() != mainTank )
    return false;
  left->hateListUpdate( pOwner, ownerHate );
  Logger::info( "Provoke and selected boss enmity ranking passed with a StayAlive boss and an add" );
  resolveHits();
  const auto mainLead = left->hateListGetValue( mainTank );
  const auto offLead = right->hateListGetValue( offTank );
  for( const auto& enemy : { left, right, pHostile } )
    enemy->setBoundEncounterId( 711 );
  pOwner->setBoundEncounterId( 711 );
  update( *pOwner, 31200 );
  if( !mainLead || !offLead || left->hateListGetValue( mainTank ) < mainLead ||
      right->hateListGetValue( offTank ) < offLead || left->hateListGetHighest() != mainTank ||
      right->hateListGetHighest() != offTank )
  {
    Logger::error( "Encounter lockout discarded tank enmity" );
    return false;
  }
  const auto hateBeforeHeal = left->hateListGetValue( healer );
  Action::ActionResult healResult( healer, pOwner );
  healResult.heal( 120, Common::TypeRecoverHp, 0, Common::ActionResultFlag::None, 0.5f );
  healResult.execute();
  if( left->hateListGetValue( healer ) <= hateBeforeHeal || !pHostile->hateListHasActor( healer ) )
  {
    Logger::error( "Cure did not generate enmity against the engaged enemies" );
    return false;
  }
  Logger::info( "Tank enmity on lockout and Cure enmity passed" );
  left->onActionHostile( healer, 2000 );
  update( *pOwner, 31700 );
  resolveHits();
  if( mainTank->getTargetId() != left->getId() || offTank->getTargetId() != right->getId() ||
      left->hateListGetHighest() != healer || left->hateListGetValue( mainTank ) <= 501 )
    return false;
  Logger::info( "Tank split, player tank ownership, native and borrowed Provoke and recast fallback passed" );
  for( const auto& enemy : { left, right, pHostile } )
    enemy->setBoundEncounterId( 0 );
  for( auto actor : { pOwner, mainTank, offTank, healer } )
    actor->setBoundEncounterId( 0 );

  // Sastasha level: recover one distant enemy with Shield Lob, then collect the second.
  if( !dismissByName( *pOwner, offTank->getName() ) )
    return false;
  pOwner->setLevel( 15 );
  defenders[ 0 ].recasts.clear();
  for( const auto& add : { left, right } )
  {
    add->hateListClear();
    add->setPos( start.x + 8.f, start.y, start.z, false );
    add->onActionHostile( pOwner, 1 );
    add->onActionHostile( healer, 2 );
  }
  update( *pOwner, 33000 );
  resolveHits();
  if( mainTank->getEffectiveLevel() != 15 || left->hateListGetHighest() != mainTank ||
      right->hateListGetHighest() != healer || defenders[ 0 ].recasts.count( provokeGroup ) )
  {
    Logger::error( "Level 15 Shield Lob failed, level {}, targets {} / {}, tank {}, distance {}",
                   mainTank->getEffectiveLevel(), left->getTargetId(), right->getTargetId(), mainTank->getId(),
                   Common::Util::distance( mainTank->getPos(), left->getPos() ) );
    return false;
  }
  update( *pOwner, 35900 );
  resolveHits();
  if( right->hateListGetHighest() != mainTank || mainTank->getTargetId() != right->getId() ||
      pHostile->hateListGetHighest() != pOwner )
    return false;
  Logger::info( "Level 15 Gladiator recovered two loose enemies in sequence without Provoke" );
  {
    Encounter::EncounterDefinition arena{};
    arena.shape = Encounter::EncounterShape::CYLINDER;
    arena.position = pOwner->getPos();
    arena.position2 = { 25.f, 10.f, 0.f };
    Encounter::Encounter fight( pZone, nullptr, arena );
    fight.onEnterRange( pOwner );
    fight.onLockout();
    for( const auto& actor : { left, right, pHostile } )
      fight.bindActor( actor );
    mainTank->setBoundEncounterId( fight.getId() );
    healer->setBoundEncounterId( fight.getId() );
    left->hateListClear();
    right->hateListClear();
    pHostile->onActionHostile( mainTank, 10000 );
    fight.engageAdd( *left, pHostile->hateListGetHighest() );
    mainTank->Chara::setPos( right->getPos(), false );
    fight.engageAdd( *right, nullptr );
    for( const auto& add : { left, right } )
      if( add->hateListGetHighest() != mainTank || add->getTargetId() != mainTank->getId() ||
          add->hateListGetValue( mainTank ) != 2 || add->hateListGetValue( pOwner ) != 1 )
      {
        Logger::error( "Add {} failed to pick tank, tank hate {}, owner hate {}", add->getId(),
                       add->hateListGetValue( mainTank ), add->hateListGetValue( pOwner ) );
        return false;
      }
    // A tie preserves the incumbent on both the server and the party HUD.
    left->setLastAttack( 12345 );
    left->onActionHostile( pOwner, 1 );
    if( left->hateListGetHighest() != mainTank || makeHateList( pOwner->getId(), left.get() )->data().List[ 0 ].Id != mainTank->getId() ||
        enmityRate( 0, 0 ) || enmityRate( 1, 200 ) || enmityRate( 1, 2 ) != 50 || enmityRate( UINT32_MAX - 1, UINT32_MAX ) != 99 )
      return false;
    // A real hit can draw one add without moving the boss or its other add.
    pOwner->setClassJob( Common::ClassJob::Lancer );
    pOwner->setLevel( 15 );
    left->onActionHostile( pOwner, 5 );
    if( left->hateListGetHighest() != pOwner || right->hateListGetHighest() != mainTank || left->getLastAttack() != 12345 )
      return false;
    update( *pOwner, 39000 );
    resolveHits();
    if( left->hateListGetHighest() != mainTank || left->getTargetId() != mainTank->getId() ||
        pHostile->hateListGetHighest() != mainTank )
    {
      Logger::error( "Companion failed to recover the player's add in a locked encounter" );
      return false;
    }
    const auto bossBefore = pHostile->hateListGetValue( healer );
    Entity::applyHealingEnmity( healer, healer, 30 );
    if( left->hateListGetValue( healer ) != 10 || right->hateListGetValue( healer ) != 10 ||
        pHostile->hateListGetValue( healer ) != bossBefore + 10 )
    {
      Logger::error( "Party heal distribution failed: {} / {} / {}", left->hateListGetValue( healer ),
                     right->hateListGetValue( healer ), pHostile->hateListGetValue( healer ) - bossBefore );
      return false;
    }
    pOwner->setClassJob( Common::ClassJob::Gladiator );
    mainTank->setBoundEncounterId( 0 );
    healer->setBoundEncounterId( 0 );
    Logger::info( "Boss add targeting, replacement wave and independent tank recovery passed" );
  }
  left->setInvincibilityType( Common::InvincibilityNone );
  left->hateListClear();
  left->resetHp();
  pOwner->initInventory();
  pOwner->setCurrentExp( 0 );
  const auto base = exd.getRow< Excel::ParamGrow >( left->getLevel() )->data().BaseExp;
  // Action tests trained Conjurer above the owner's Lv15 Gladiator.
  // Both direct and periodic kills should grant the +100% Armoury bonus once.
  if( pOwner->getLevel() != 15 || pOwner->getLevelForClass( Common::ClassJob::Conjurer ) <= 15 )
    return false;
  pOwner->expChain() = {};
  const auto scaledExp = OfflineRules::scale( base, OfflineRules::get().monsterExp );
  const auto killExp = 2 * scaledExp;
  const auto lethal = left->getHp();
  Entity::applyCombatDamage( *left, pOwner, lethal, lethal, false );
  Entity::applyCombatDamage( *left, pOwner, lethal, lethal, false );
  if( left->isAlive() || mainTank->getCurrentExp() || pOwner->getCurrentExp() != killExp ||
      pOwner->getCurrency( Common::CurrencyType::Gil ) != OfflineRules::get().monsterGil )
    return false;
  Logger::info( "One-hit kill awarded field EXP with Armoury and gil exactly once" );
  right->hateListClear();
  right->resetHp();
  right->setInvincibilityType( Common::InvincibilityStayAlive );
  const auto beforeTick = pOwner->getCurrentExp();
  Entity::applyCombatDamage( *right, pOwner, right->getHp(), 1, true, true );
  if( right->getHp() != 1 || pOwner->getCurrentExp() != beforeTick )
    return false;
  right->setInvincibilityType( Common::InvincibilityNone );
  Entity::applyCombatDamage( *right, pOwner, 1, 1, true, true );
  Entity::applyCombatDamage( *right, pOwner, 1, 1, true, true );
  // The second eligible kill earns chain one, including on periodic damage.
  // The repeated hit on the dead target must award neither EXP nor gil.
  const auto chainedExp = OfflineRules::scale( scaledExp, 240 );
  if( right->isAlive() || pOwner->getCurrentExp() != beforeTick + chainedExp ||
      pOwner->getCurrency( Common::CurrencyType::Gil ) != 2 * OfflineRules::get().monsterGil )
  {
    Logger::error( "Periodic chain kill expected {} EXP, gained {}", chainedExp, pOwner->getCurrentExp() - beforeTick );
    return false;
  }
  Logger::info( "Periodic kill respected stay-alive and awarded chained EXP once" );
  for( const auto& add : { left, right } )
  {
    add->hateListClear();
    add->clearInRangeSet();
    pZone->removeActor( add );
  }
  pHostile->hateListClear();
  logout( *pOwner );

  {
    // Two healers can prepare different effects concurrently, but should never
    // duplicate a cast while the first one is pending or already active.
    pOwner->m_characterId = 128;
    pOwner->setLevel( 52 );
    refreshStats( *pOwner, ownerGear );
    pOwner->resetHp();
    pOwner->removeCondition( Common::PlayerCondition::InCombat );
    OfflineRoster::Lineup supportParty{};
    supportParty[ 0 ] = { 6, 1, true, "Party Conjurer" };
    supportParty[ 1 ] = { 24, 1, true, "Party Mage" };
    supportParty[ 2 ] = { 23, 1, true, "Party Bard" };
    supportParty[ 3 ] = { 22, 1, true, "Party Dragoon" };
    supportParty[ 4 ] = { 20, 1, true, "Party Monk" };
    for( auto& slot : supportParty )
      if( slot.job )
        OfflineRoster::applyDefaults( slot );
    persist( partyFolder + "128.party", OfflineRoster::write( supportParty ) );
    Tests::SimulationClock::Scope buffClock( Common::Util::getTimeMs() );
    if( !loginAndCall( *pOwner, 10000 ) )
      return false;
    auto& helpers = rosters.at( 128 ).companions;
    update( *pOwner, 10500 );
    uint32_t longest = 0;
    for( size_t i = 0; i < 3; ++i )
    {
      auto cast = helpers[ i ].pActor ? helpers[ i ].pActor->getCurrentAction() : nullptr;
      if( !cast || cast->getId() != ( i == 0 ? 123 : i == 1 ? 191 : 105 ) )
      {
        Logger::error( "Party buff selection failed for slot {}, action {}", i, cast ? cast->getId() : 0 );
        return false;
      }
      longest = std::max< uint32_t >( longest, cast->getCastTime() );
    }
    // The first player action update can add one 100 ms server tick to a cast.
    buffClock.advance( longest + 200 );
    update( *pOwner, 17000 );
    resolveHits();
    auto song = helpers[ 2 ].pActor->getStatusEffectById( 133 );
    if( !song )
      return false;
    song->setLastTick( Common::Util::getTimeMs() - 3000 );
    helpers[ 2 ].pActor->updateStatusEffects();
    update( *pOwner, 18000 );
    for( const auto& ally : { pOwner, helpers[ 0 ].pActor, helpers[ 1 ].pActor, helpers[ 2 ].pActor,
                              helpers[ 3 ].pActor, helpers[ 4 ].pActor } )
    {
      if( !ally || !ally->hasStatusEffect( 146 ) || !ally->hasStatusEffect( 151 ) ||
          !ally->hasStatusEffect( ally == helpers[ 2 ].pActor ? 133 : 134 ) || ally->hasAction() )
      {
        Logger::error( "Party buff snapshot failed for {}, Protect {}, Stoneskin {}, Swiftsong {}, casting {}",
                       ally ? ally->getName() : "missing", ally && ally->hasStatusEffect( 146 ),
                       ally && ally->hasStatusEffect( 151 ), ally && ally->hasStatusEffect( 134 ), ally && ally->hasAction() );
        return false;
      }
    }
    pOwner->removeSingleStatusEffectById( 146 );
    update( *pOwner, 19000 );
    auto refreshCast = helpers[ 0 ].pActor->getCurrentAction();
    if( !refreshCast || refreshCast->getId() != 123 || helpers[ 1 ].pActor->hasAction() )
    {
      Logger::error( "Party Protect refresh missing or duplicated" );
      return false;
    }
    pHostile->setBoundEncounterId( pOwner->getBoundEncounterId() );
    pHostile->setPos( pOwner->getPos(), false );
    pHostile->resetHp();
    pOwner->setHp( pOwner->getMaxHp() / 2 );
    displace( *helpers[ 4 ].pActor, pOwner->getPos() );
    pOwner->setTargetId( pHostile->getId() );
    pHostile->aggro( pOwner );
    update( *pOwner, 19500 );
    resolveHits();
    if( !refreshCast->isInterrupted() || !pOwner->hasStatusEffect( 786 ) || !pOwner->hasStatusEffect( 102 ) ||
        pOwner->getModifier( Common::ParamModifier::HealingMagicRecoveryPercent ) < 1.19f ||
        pOwner->getModifier( Common::ParamModifier::CriticalHit ) < 15.f )
    {
      Logger::error( "Party pull interrupt {}, Litany {}, Mantra {}", refreshCast->isInterrupted(),
                     pOwner->hasStatusEffect( 786 ), pOwner->hasStatusEffect( 102 ) );
      return false;
    }
    pHostile->hateListClear();
    pOwner->removeSingleStatusEffectById( 786 );
    pOwner->removeSingleStatusEffectById( 102 );
    pOwner->removeCondition( Common::PlayerCondition::InCombat );
    pOwner->removeSingleStatusEffectById( 151 );
    pOwner->removeSingleStatusEffectById( 134 );
    logout( *pOwner );
    Logger::info( "Companion party buff casts, coverage, refresh and pull interruption passed" );
  }

  {
    using Pet = Entity::SummonedPet;
    const auto fail = []( int line ) {
      Logger::error( "Virtual party pet regression at line {}", line );
      return false;
    };
    Tests::SimulationClock::Scope petClock( Common::Util::getTimeMs() );
    pOwner->m_characterId = 129;
    pOwner->clearInRangeSet();
    pOwner->addInRangeActor( pHostile );
    pHostile->addInRangeActor( pOwner );
    pOwner->setLevel( 50 );
    refreshStats( *pOwner, ownerGear );
    pOwner->resetHp();
    pOwner->setTargetId( Common::INVALID_GAME_OBJECT_ID64 );
    OfflineRoster::Lineup team{};
    team[ 0 ] = { 26, 1, true, "Party Arcanist" };
    team[ 1 ] = { 27, 1, true, "Party Summoner" };
    team[ 2 ] = { 28, 1, true, "Party Scholar" };
    team[ 3 ] = { 31, 1, true, "Party Machinist" };
    for( auto& slot : team )
      if( slot.job )
        OfflineRoster::applyDefaults( slot );
    // Only the fairy can heal in this test.
    team[ 2 ].rules[ 0 ] = { OfflineRoster::Always, OfflineRoster::Wait, true };
    persist( partyFolder + "129.party", OfflineRoster::write( team ) );
    if( !loginAndCall( *pOwner, Common::Util::getTimeMs() ) )
      return fail( __LINE__ );
    auto acn = find( FIRST_COMPANION_ID );
    auto smn = find( FIRST_COMPANION_ID + 1 );
    auto sch = find( FIRST_COMPANION_ID + 2 );
    auto mch = find( FIRST_COMPANION_ID + 3 );
    if( !acn || !smn || !sch || !mch ) return fail( __LINE__ );
    const auto advancePets = [&]( int steps ) {
      for( int i = 0; i < steps; ++i )
      {
        petClock.advance( 200 );
        const auto now = Common::Util::getTimeMs();
        update( *pOwner, now );
        for( auto member : { acn, smn, sch, mch } )
          if( auto pet = member->summon().actor( *member ) )
          {
            // The test zone has no live player updating its visibility cells.
            if( !pet->isInRangeSet( pHostile ) )
            {
              pet->addInRangeActor( pHostile );
              pHostile->addInRangeActor( pet );
            }
            pet->update( now );
          }
        Common::Service< Manager::TaskMgr >::ref().update( now );
      }
    };
    advancePets( 3 );
    if( !smn->getCurrentAction() || smn->getCurrentAction()->getId() != 165 || smn->summon().kind() )
      return fail( __LINE__ );
    advancePets( 45 );
    auto carbuncle = acn->summon().actor( *acn );
    auto garuda = smn->summon().actor( *smn );
    auto eos = sch->summon().actor( *sch );
    if( !carbuncle || acn->summon().kind() != Pet::Emerald || !garuda || smn->summon().kind() != Pet::Garuda ||
        !eos || sch->summon().kind() != Pet::Eos || mch->summon().kind() ||
        smn->lookupTargetById( garuda->getId() ) != garuda || !eos->canResolveAction( *acn ) )
      return fail( __LINE__ );
    acn->setHp( acn->getMaxHp() / 2 );
    const auto wounded = acn->getHp();
    advancePets( 4 );
    auto embrace = eos->getCurrentAction();
    if( !embrace || embrace->getId() != 802 || embrace->getTargetId() != acn->getId() )
      return fail( __LINE__ );
    advancePets( 21 );
    if( acn->getHp() <= wounded + acn->getMaxHp() / 10 || sch->summon().actor( *sch ) != eos ||
        smn->summon().actor( *smn ) != garuda || acn->summon().actor( *acn ) != carbuncle )
      return fail( __LINE__ );
    acn->resetHp();

    pHostile->resetHp();
    pOwner->setTargetId( pHostile->getId() );
    pHostile->aggro( pOwner );
    advancePets( 35 );
    auto rook = mch->summon().actor( *mch );
    if( !rook || mch->summon().kind() != Pet::Rook || !pHostile->hateListHasActor( rook ) ||
        !pHostile->hateListHasActor( garuda ) || !pHostile->hateListHasActor( carbuncle ) )
      return fail( __LINE__ );
    pHostile->hateListClear();
    pOwner->removeCondition( Common::PlayerCondition::InCombat );
    pOwner->setTargetId( Common::INVALID_GAME_OBJECT_ID64 );
    advancePets( 2 );
    if( mch->summon().kind() || pZone->getActiveBNpcByEntityId( rook->getId() ) ||
        !dismissByName( *pOwner, acn->getName() ) || pZone->getActiveBNpcByEntityId( carbuncle->getId() ) )
      return fail( __LINE__ );
    // A second pull with three engaged enemies should use Bishop at the pack.
    advancePets( 30 );
    const auto addEnemy = [&]( bool engaged ) {
      auto mob = std::make_shared< Entity::BNpc >( pZone->getNextActorId(), pInfo, *pZone, 10000, Common::Enemy );
      mob->setPos( pHostile->getPos(), false );
      pZone->pushActor( mob );
      pOwner->addInRangeActor( mob );
      mob->addInRangeActor( pOwner );
      if( engaged )
        mob->hateListAdd( pOwner, 1 );
      return mob;
    };
    auto first = addEnemy( true );
    auto second = addEnemy( true );
    auto idle = addEnemy( false );
    pHostile->resetHp();
    pOwner->setTargetId( pHostile->getId() );
    pHostile->aggro( pOwner );
    advancePets( 20 );
    auto bishop = mch->summon().actor( *mch );
    if( !bishop || mch->summon().kind() != Pet::Bishop ||
        Common::Util::distance( bishop->getPos(), pHostile->getPos() ) > 1.f )
      return fail( __LINE__ );
    for( auto enemy : { first, second, idle } )
    {
      bishop->addInRangeActor( enemy );
      enemy->addInRangeActor( bishop );
    }
    advancePets( 20 );
    if( idle->getHp() != idle->getMaxHp() || !idle->getHateList().empty() )
      return fail( __LINE__ );
    for( auto enemy : { first, second, idle } )
    {
      if( enemy != idle && !enemy->hateListHasActor( bishop ) )
        return fail( __LINE__ );
      enemy->hateListClear();
      enemy->clearInRangeSet();
      pZone->removeActor( enemy );
    }
    pHostile->hateListClear();
    pOwner->removeCondition( Common::PlayerCondition::InCombat );
    pOwner->setTargetId( Common::INVALID_GAME_OBJECT_ID64 );
    pOwner->setLevel( 34 );
    syncLevels( *pOwner );
    if( pZone->getActiveBNpcByEntityId( garuda->getId() ) ) return fail( __LINE__ );
    advancePets( 55 );
    auto ifrit = smn->summon().actor( *smn );
    if( !ifrit || smn->summon().kind() != Pet::Ifrit || ifrit->getLevel() != 34 )
      return fail( __LINE__ );
    auto fairy = sch->summon().actor( *sch );
    if( !fairy ) return fail( __LINE__ );
    sch->setHp( 0 );
    sch->setStatus( Common::ActorStatus::Dead );
    advancePets( 2 );
    if( pZone->getActiveBNpcByEntityId( fairy->getId() ) || sch->summon().kind() )
      return fail( __LINE__ );
    pOwner->setTerritoryId( pCity->getGuId() );
    pOwner->setTerritoryTypeId( pCity->getTerritoryTypeId() );
    advancePets( 2 );
    if( pZone->getActiveBNpcByEntityId( ifrit->getId() ) || smn->summon().kind() )
      return fail( __LINE__ );
    logout( *pOwner );
    pOwner->setTerritoryId( pZone->getGuId() );
    pOwner->setTerritoryTypeId( pZone->getTerritoryTypeId() );
    Logger::info( "Virtual party pets passed independent casts, healing, attacks, level sync and cleanup" );
  }
  {
    Tests::SimulationClock::Scope rescueClock( Common::Util::getTimeMs() );
    const auto fail = []( int line ) {
      Logger::error( "Virtual party KO recovery failed at line {}", line );
      return false;
    };
    pOwner->m_characterId = 131;
    pOwner->clearInRangeSet();
    pOwner->setLevel( 50 );
    refreshStats( *pOwner, ownerGear );
    pOwner->resetHp();
    pOwner->removeCondition( Common::PlayerCondition::InCombat );
    OfflineRoster::Lineup team{};
    team[ 0 ] = { 31, 1, true, "Fallen" };
    team[ 1 ] = { 27, 1, true, "Rescuer" };
    team[ 2 ] = { 26, 1, true, "Backup" };
    for( auto& slot : team )
      if( slot.job ) OfflineRoster::applyDefaults( slot );
    persist( partyFolder + "131.party", OfflineRoster::write( team ) );
    if( !loginAndCall( *pOwner, Common::Util::getTimeMs() ) ) return fail( __LINE__ );
    auto fallen = find( FIRST_COMPANION_ID );
    auto rescuer = find( FIRST_COMPANION_ID + 1 );
    auto backup = find( FIRST_COMPANION_ID + 2 );
    if( !fallen || !rescuer || !backup ) return fail( __LINE__ );
    const auto advance = [&]( int steps ) {
      for( int step = 0; step < steps; ++step )
      {
        rescueClock.advance( 200 );
        const auto now = Common::Util::getTimeMs();
        update( *pOwner, now );
        Common::Service< Manager::TaskMgr >::ref().update( now );
      }
    };
    pOwner->setCondition( Common::PlayerCondition::InCombat );
    fallen->die();
    advance( 1 );
    auto& rescuers = rosters.at( 131 ).companions;
    if( rescuers[ 1 ].recasts[ swiftGroup ] <= Common::Util::getTimeMs() ||
        rescuers[ 2 ].recasts[ swiftGroup ] || backup->hasAction() || rescuer->hasAction() )
      return fail( __LINE__ );
    advance( 7 );
    if( !fallen->isAlive() || !fallen->hasStatusEffect( Action::Resurrection::Weakness ) ||
        rescuer->hasStatusEffect( 167 ) || rescuers[ 2 ].recasts[ swiftGroup ] || backup->hasAction() ||
        rescuers[ 1 ].recasts[ 58 ] <= Common::Util::getTimeMs() )
      return fail( __LINE__ );
    Logger::info( "Borrowed Swiftcast and instant Resurrection consumed one cooldown and reserved one target" );
    fallen->removeSingleStatusEffectById( Action::Resurrection::Weakness );
    advance( 12 );
    fallen->die();
    advance( 2 );
    auto cast = rescuer->getCurrentAction();
    if( !cast || cast->getId() != Action::Resurrection::Resurrect || cast->getTargetId() != fallen->getId() ||
        ( backup->hasAction() && Action::Resurrection::isSpell( backup->getCurrentAction()->getId() ) ) )
      return fail( __LINE__ );
    // Combat ends mid-cast. The KO slot runs first, including on the impact tick.
    pOwner->removeCondition( Common::PlayerCondition::InCombat );
    advance( 6 );
    if( fallen->isAlive() || cast->isInterrupted() ) return fail( __LINE__ );
    advance( 42 );
    if( !fallen->isAlive() || !fallen->hasStatusEffect( Action::Resurrection::Weakness ) ||
        fallen->getHp() == fallen->getMaxHp() ) return fail( __LINE__ );

    // Without a living caster, wait through combat and a rapid re-pull.
    pOwner->setCondition( Common::PlayerCondition::InCombat );
    rescuer->die();
    backup->die();
    advance( 8 );
    pOwner->removeCondition( Common::PlayerCondition::InCombat );
    advance( 1 );
    pOwner->setCondition( Common::PlayerCondition::InCombat );
    advance( 8 );
    if( rescuer->isAlive() || backup->isAlive() ) return fail( __LINE__ );
    pOwner->removeCondition( Common::PlayerCondition::InCombat );
    advance( 4 );
    for( const auto& member : { rescuer, backup } )
      if( !member->isAlive() || member->getStatus() != Common::ActorStatus::Idle ||
          member->getHp() != member->getMaxHp() || member->getMp() != member->getMaxMp() ||
          member->hasStatusEffect( Action::Resurrection::Weakness ) ||
          !pOwner->hasSpawnedActor( member->getId() ) || Common::Util::distance( member->getPos(), pOwner->getPos() ) > 10.f )
        return fail( __LINE__ );
    Logger::info( "Virtual party damage caster rescue, single Raise, deferred impact and post-combat Return passed" );

    // In Toto-Rak the Return landing and the follow destination are different.
    auto duty = createPartyInstance( 1 );
    if( !duty || !beginDuty( *pOwner, 7 ) ) return fail( __LINE__ );
    const auto previous = pOwner->getPos();
    const auto entrance = duty->getEntrancePosition().first;
    auto room = duty->getEncounter( "FirstCoeurl" );
    auto boss = room ? room->getBNpc( 3642541 ) : nullptr;
    if( !boss ) return fail( __LINE__ );
    const auto leader = boss->getPos() + Common::Vector3{ -3, 0, 0 };
    pOwner->setTerritoryId( duty->getGuId() );
    pOwner->setTerritoryTypeId( duty->getTerritoryTypeId() );
    pOwner->setPos( leader, false );
    duty->setState( InstanceContentState::DutyInProgress );
    advance( 2 );
    if( !pOwner->hasSpawnedActor( rescuer->getId() ) ) return fail( __LINE__ );
    rescuer->die();
    advance( 4 );
    if( !rescuer->isAlive() || Common::Util::distance( rescuer->getPos(), entrance ) > 10.f ||
        Common::Util::distance( pOwner->getPos(), leader ) > 0.1f ) return fail( __LINE__ );
    advance( 2 );
    if( Common::Util::distance( rescuer->getPos(), leader ) > 10.f ) return fail( __LINE__ );
    logout( *pOwner );
    pOwner->setTerritoryId( pZone->getGuId() );
    pOwner->setTerritoryTypeId( pZone->getTerritoryTypeId() );
    pOwner->setPos( previous, false );
    territoryMgr.removeTerritoryInstance( duty->getGuId() );
    Logger::info( "Virtual party duty entrance Return and regroup passed" );
  }
  // Verify that the normal party loop actually delivers the selected stances
  // through ActionMgr and deferred effects, then removes them on sync.
  {
    Tests::SimulationClock::Scope partyClock( Common::Util::getTimeMs() );
    const auto previous = pOwner->getClass();
    pOwner->m_characterId = 130;
    pOwner->setClassJob( Common::ClassJob::Archer );
    pOwner->setLevel( 60 );
    refreshStats( *pOwner, ownerGear );
    pOwner->resetHp();
    pOwner->removeCondition( Common::PlayerCondition::InCombat );
    pOwner->setTargetId( Common::INVALID_GAME_OBJECT_ID64 );
    OfflineRoster::Lineup team{};
    team[ 0 ] = { 19, 1, true, "Oath" };
    team[ 1 ] = { 21, 1, true, "Defiance" };
    team[ 2 ] = { 32, 1, true, "Grit" };
    team[ 3 ] = { 20, 1, true, "Fists" };
    team[ 4 ] = { 30, 1, true, "Kiss" };
    for( auto& slot : team )
      if( slot.job ) OfflineRoster::applyDefaults( slot );
    persist( partyFolder + "130.party", OfflineRoster::write( team ) );
    if( !loginAndCall( *pOwner, Common::Util::getTimeMs() ) ) return false;
    for( int step = 0; step < 6; ++step )
    {
      partyClock.advance( 350 );
      update( *pOwner, Common::Util::getTimeMs() );
      resolveHits();
    }
    const auto& group = rosters.at( 130 ).companions;
    constexpr uint16_t statuses[] = { 79, 91, 743, 103, 490 };
    for( size_t i = 0; i < std::size( statuses ); ++i )
    {
      const auto& member = group[ i ].pActor;
      if( !member || !member->hasStatusEffect( statuses[ i ] ) )
      {
        Logger::error( "Party member {} missing stance {} after preparation", i, statuses[ i ] );
        return false;
      }
    }
    const auto tanksCanProvoke = [&] {
      return CompanionCombat::borrowedReady( *group[ 1 ].pActor, 18, {}, 0 ) &&
             CompanionCombat::borrowedReady( *group[ 2 ].pActor, 18, {}, 0 );
    };
    if( !tanksCanProvoke() ) return false;
    pOwner->setLevelSync( 15 );
    syncLevels( *pOwner );
    for( size_t i = 0; i < std::size( statuses ); ++i )
      if( group[ i ].pActor->hasStatusEffect( statuses[ i ] ) ) return false;
    for( size_t i : { 1, 2 } )
      if( group[ i ].pActor->getBorrowAction()[ 0 ] != 12 || group[ i ].pActor->getBorrowAction()[ 1 ] ||
          Action::AdditionalActions::canUse( *group[ i ].pActor, 18 ) ) return false;
    pOwner->setLevelSync( 0 );
    syncLevels( *pOwner );
    if( !tanksCanProvoke() ) return false;
    logout( *pOwner );
    pOwner->setClassJob( previous );
    Logger::info( "Virtual party stance activation and sync-down cleanup passed" );
  }
  {
    using namespace CompanionCombat;
    using Job = Common::ClassJob;
    Tests::SimulationClock::Scope tacticsClock( Common::Util::getTimeMs() );
    const auto fail = []( int line ) {
      Logger::error( "Virtual party job tactics failed at line {}", line );
      return false;
    };
    Logger::info( "Checking virtual party job choices and level sync" );
    auto make = [&]( Job job ) {
      auto actor = Entity::make_Player();
      actor->setId( 0x10001000 + static_cast< uint32_t >( job ) );
      actor->m_customize[ Common::CharaLook::Race ] = 1;
      actor->m_customize[ Common::CharaLook::Tribe ] = 1;
      actor->initInventory();
      actor->setClassJob( job );
      actor->setLevel( 60 );
      CompanionGear gear;
      refreshStats( *actor, gear );
      actor->resetHp();
      actor->resetMp();
      actor->setTp( 1000 );
      return actor;
    };
    auto grant = []( const Entity::PlayerPtr& actor, uint16_t status, uint16_t stacks = 0 ) {
      auto effect = StatusEffect::make_StatusEffect( status, actor, actor, 30000, 3000 );
      effect->setParam( stacks );
      actor->addStatusEffect( effect );
    };
    const Recasts weaving{ { 58, 2400 } };
    pHostile->resetHp();
    for( auto job : { Job::Gladiator, Job::Pugilist, Job::Marauder, Job::Lancer, Job::Archer, Job::Conjurer,
                      Job::Thaumaturge, Job::Arcanist, Job::Rogue, Job::Paladin, Job::Monk, Job::Warrior,
                      Job::Dragoon, Job::Bard, Job::Whitemage, Job::Blackmage, Job::Summoner, Job::Scholar,
                      Job::Ninja, Job::Machinist, Job::Darkknight, Job::Astrologian } )
    {
      auto actor = make( job );
      const auto role = exd.getRow< Excel::ClassJob >( static_cast< uint8_t >( job ) );
      for( uint8_t level : { 60, 15, 1, 26, 34, 50 } )
      {
        actor->setLevel( level );
        equipCrossClass( *actor );
        const auto count = exd.getRow< Excel::ParamGrow >( level )->data().ApplyAction / ( role->data().JobIndex ? 2 : 1 );
        const auto& slots = actor->getBorrowAction();
        std::set< uint32_t > unique;
        for( size_t i = 0; i < slots.size(); ++i )
        {
          if( !slots[ i ] ) continue;
          if( i >= count || i != unique.size() || !unique.insert( slots[ i ] ).second ||
              !Action::AdditionalActions::canUse( *actor, slots[ i ] ) ||
              exd.getRow< Excel::Action >( slots[ i ] )->data().Level > level ) return fail( __LINE__ );
        }
        if( level == 60 && unique.size() != count )
        {
          Logger::error( "Cross-class slots for job {} expected {}, got {}", static_cast< int >( job ), count, unique.size() );
          return fail( __LINE__ );
        }
        if( ( job == Job::Warrior || job == Job::Darkknight ) &&
            borrowedReady( *actor, 18, {}, 0 ) != ( level >= 22 ) ) return fail( __LINE__ );
      }
    }
    auto ranged = make( Job::Bard );
    equipCrossClass( *ranged );
    ranged->setTp( 200 );
    if( borrowedSupport( *ranged, *pHostile, weaving, 0, false ) != 80 ) return fail( __LINE__ );
    ranged->setTp( 1000 );
    if( borrowedSupport( *ranged, *pHostile, weaving, 0, false ) != 59 ) return fail( __LINE__ );
    ranged->setHp( 1 );
    if( borrowedSupport( *ranged, *pHostile, weaving, 0, false ) != 57 ) return fail( __LINE__ );
    auto caster = make( Job::Blackmage );
    equipCrossClass( *caster );
    if( borrowedSupport( *caster, *pHostile, {}, 0, false ) != 101 ) return fail( __LINE__ );
    if( !Action::AdditionalActions::update( *caster, 0, 0, 0 ) ||
        borrowedSupport( *caster, *pHostile, {}, 0, false ) == 101 ) return fail( __LINE__ );
    Logger::info( "Cross-class slot, donor, sync and tactical checks passed for 22 classes and jobs" );
    struct Toggle { Job job; uint16_t action, status; };
    for( const auto& row : { Toggle{ Job::Paladin, 28, 79 }, Toggle{ Job::Warrior, 48, 91 },
                            Toggle{ Job::Darkknight, 3629, 743 }, Toggle{ Job::Monk, 63, 103 },
                            Toggle{ Job::Ninja, 2252, 490 }, Toggle{ Job::Bard, 3559, 865 },
                            Toggle{ Job::Machinist, 2880, 858 }, Toggle{ Job::Astrologian, 3604, 839 } } )
    {
      auto actor = make( row.job );
      auto data = exd.getRow< Excel::Action >( row.action );
      if( !data || stance( *actor, {}, 0, true, false, true ) != row.action ||
          stance( *actor, { { data->data().RecastGroup, 500 } }, 0, true, false, true ) == row.action )
      {
        Logger::error( "Expected stance {}, got {} at level {} with {} MP", row.action,
                       stance( *actor, {}, 0, true, false, true ), actor->getEffectiveLevel(), actor->getMp() );
        return fail( __LINE__ );
      }
      actor->setLevelSync( 15 );
      if( stance( *actor, {}, 0, true, false, true ) == row.action ) return fail( __LINE__ );
      actor->setLevelSync( 0 );
      grant( actor, row.status );
      if( stance( *actor, {}, 0, true, false, true ) == row.action ) return fail( __LINE__ );
      actor->setLevelSync( 15 );
      syncStances( *actor );
      if( actor->hasStatusEffect( row.status ) ) return fail( __LINE__ );
    }
    auto paladin = make( Job::Paladin );
    auto warrior = make( Job::Warrior );
    auto dark = make( Job::Darkknight );
    if( stance( *paladin, {}, 0, false, false, true ) != 26 ||
        stance( *warrior, {}, 0, false, false, true ) != 3548 ) return fail( __LINE__ );
    grant( dark, 743 );
    if( stance( *dark, {}, 0, true, false, true ) != 3628 ) return fail( __LINE__ );
    for( const auto& actor : { paladin, warrior, dark } )
    {
      const auto opener = actor == paladin ? 9 : actor == warrior ? 31 : 3617;
      actor->setLastComboActionId( opener );
      if( tankAttack( *actor, *pHostile, {}, 0, false ) != ( actor == paladin ? 11 : actor == warrior ? 35 : 3619 ) ||
          tankAttack( *actor, *pHostile, {}, 0, true ) != ( actor == paladin ? 15 : actor == warrior ? 37 : 3623 ) )
        return fail( __LINE__ );
    }
    paladin->setLastComboActionId( 15 );
    if( tankAttack( *paladin, *pHostile, {}, 0, true ) != 3538 ) return fail( __LINE__ );
    grant( warrior, 729 );
    grant( warrior, 734 );
    if( tankAttack( *warrior, *pHostile, {}, 0, true ) != 3549 ) return fail( __LINE__ );

    auto white = make( Job::Whitemage );
    auto scholar = make( Job::Scholar );
    auto astro = make( Job::Astrologian );
    if( singleHeal( *white, *paladin, 10, true, weaving, 0, 120 ) != 140 ||
        singleHeal( *white, *paladin, 40, true, weaving, 0, 120 ) != 3570 ||
        singleHeal( *white, *paladin, 60, true, {}, 0, 120 ) != 137 ||
        singleHeal( *astro, *paladin, 25, true, weaving, 0, 3594 ) != 3614 ||
        stance( *astro, {}, 0, false, true, false ) != 3605 ) return fail( __LINE__ );
    grant( astro, 839 );
    if( stance( *astro, {}, 0, false, true, true ) ||
        singleHeal( *astro, *paladin, 60, true, {}, 0, 3594 ) != 3595 ||
        singleHeal( *scholar, *paladin, 20, true, {}, 0, 190 ) != 185 ) return fail( __LINE__ );
    grant( scholar, 304, 1 );
    if( singleHeal( *scholar, *paladin, 20, true, weaving, 0, 190 ) != 189 ) return fail( __LINE__ );
    white->setMp( 0 );
    if( recoverMana( *white, {}, 0 ) != 130 ) return fail( __LINE__ );

    auto mage = make( Job::Blackmage );
    if( supportAction( *mage, *pHostile, {}, 0, false ) != 3575 ) return fail( __LINE__ );
    grant( mage, 175 );
    grant( mage, 868 );
    if( selectAttack( *mage, *pHostile, {}, 0 ) != 3577 ) return fail( __LINE__ );
    grant( mage, 165 );
    if( selectAttack( *mage, *pHostile, {}, 0 ) != 152 ) return fail( __LINE__ );
    mage->setMp( 0 );
    if( selectAttack( *mage, *pHostile, {}, 0 ) != 149 ) return fail( __LINE__ );
    auto summoner = make( Job::Summoner );
    if( selectAttack( *summoner, *pHostile, {}, 0 ) != 3580 ) return fail( __LINE__ );
    auto machinist = make( Job::Machinist );
    grant( machinist, 858 );
    if( selectAttack( *machinist, *pHostile, weaving, 0 ) != 2874 ) return fail( __LINE__ );
    auto bard = make( Job::Bard );
    grant( bard, 865 );
    for( auto dot : { 124, 129 } )
      pHostile->addStatusEffect( StatusEffect::make_StatusEffect( dot, bard, pHostile, 2000, 3000 ) );
    grant( bard, 130 );
    if( selectAttack( *bard, *pHostile, {}, 0 ) != 3560 ) return fail( __LINE__ );
    pHostile->removeStatusEffectById( { 124, 129 } );

    auto monk = make( Job::Monk );
    grant( monk, 107 );
    if( selectAttack( *monk, *pHostile, {}, 0 ) != 74 ||
        preferredFacing( *monk, *pHostile, weaving, 0 ) != Action::Facing::Flank ) return fail( __LINE__ );
    auto dragoon = make( Job::Dragoon );
    grant( dragoon, 736 );
    grant( dragoon, 802 );
    if( selectAttack( *dragoon, *pHostile, {}, 0 ) != 3554 ||
        preferredFacing( *dragoon, *pHostile, weaving, 0 ) != Action::Facing::Flank ) return fail( __LINE__ );
    auto ninja = make( Job::Ninja );
    if( ninjutsu( *ninja, weaving, 0 ) != 2263 ) return fail( __LINE__ );
    grant( ninja, 496, Action::Ninja::append( 3, 2 ) );
    if( ninjutsu( *ninja, {}, 0 ) != 2259 ) return fail( __LINE__ );
    ninja->getStatusEffectById( 496 )->setParam( Action::Ninja::append( Action::Ninja::append( 3, 2 ), 1 ) );
    if( ninjutsu( *ninja, {}, 0 ) != 2269 ) return fail( __LINE__ );
    Logger::info( "Virtual party tactics passed for 13 ARR and Heavensward jobs" );
  }
  if( std::getenv( "XIV_ACTION_TEST_ONLY" ) )
    return true;

  pOwner->m_characterId = 125;
  pOwner->setLevel( 28 );
  pHostile->clearInRangeSet();
  pOwner->clearInRangeSet();
  pZone->removeActor( pHostile );
  Logger::info( "Companion dismissal, delayed hit and logout enmity cleanup passed" );

  auto& loot = Common::Service< Manager::LootTableMgr >::ref();
  const auto rewards = loot.getDungeonGear();
  auto pTortoise = loot.getMonsterLoot( 243 );
  if( !pTortoise || pTortoise->lootTable != "bnpc_ironTortoise" || loot.getMonsterLoot( 0 ) )
    return false;
  for( size_t i = 0; i < 32; ++i )
    for( const auto& item : loot.rollLoot( pTortoise->lootTable ).items )
      if( !item.id || !item.quantity )
        return false;
  size_t winners = 0;
  for( int id = 1; id <= static_cast< int >( Common::ClassJob::Astrologian ); ++id )
  {
    if( !isCombat( id ) )
      continue;
    auto pTest = Entity::make_Player();
    pTest->m_customize[ Common::CharaLook::Race ] = 1;
    pTest->m_customize[ Common::CharaLook::Gender ] = 0;
    pTest->m_customize[ Common::CharaLook::Tribe ] = 1;
    pTest->setClassJob( static_cast< Common::ClassJob >( id ) );
    CompanionGear gear;
    auto path = partyFolder + "gear-" + std::to_string( id );
    if( !gear.load( path, 125, 0 ) )
      return false;
    for( int level : { 1, 10, 30, 50, 60 } )
    {
      pTest->setLevel( level );
      refreshStats( *pTest, gear );
      pTest->setTp( 1000 );
      const auto skill = CompanionCombat::selectAttack( *pTest, *pHostile, {}, 0 );
      auto pAction = exd.getRow< Excel::Action >( skill );
      if( !skill || !pAction || pAction->data().Level > level || pAction->data().ComboParent ||
          !Action::ActionLut::validEntryExists( skill ) ||
          CompanionCombat::ready( *pTest, skill, { { pAction->data().RecastGroup, 1000 } }, 500 ) )
      {
        Logger::error( "Rotation opener {} invalid for job {} at level {}", skill, id, level );
        return false;
      }
      auto pWeapon = pTest->getEquippedWeapon();
      if( !pWeapon || !pWeapon->getModelId1() || !pWeapon->getDelay() || !pWeapon->getWeaponDmg() )
      {
        Logger::error( "Missing companion weapon for job {} level {}", id, level );
        return false;
      }
      std::set< uint64_t > ids;
      for( int slot = Common::MainHand; slot <= Common::SoulCrystal; ++slot )
      {
        auto pItem = gear.getEquipped()->getItem( slot );
        bool required = true;
        if( slot == Common::OffHand )
          required = pWeapon->getSlot() == Common::CharaMainHand;
        if( slot == Common::SoulCrystal )
          required = exd.getRow< Excel::ClassJob >( id )->data().JobCrystalItemId != 0;
        if( required != static_cast< bool >( pItem ) || ( pItem && !ids.insert( pItem->getUId() ).second ) )
        {
          Logger::error( "Invalid gear for job {} level {} slot {} weapon {}", id, level, slot, pWeapon->getId() );
          return false;
        }
      }
      for( const auto& [ slot, pItem ] : gear.getBag()->getItemMap() )
      {
        if( !ids.insert( pItem->getUId() ).second )
          return false;
      }
      if( level == 60 && ( !gear.getBag()->getEntryCount() || pTest->getItemLevel() < 50 ) )
      {
        Logger::error( "Missing upgrades for job {} average item level {}", id, pTest->getItemLevel() );
        return false;
      }
    }

    if( pTest->getClass() == Common::ClassJob::Dragoon )
    {
      pTest->setLastComboActionId( 75 );
      if( CompanionCombat::selectAttack( *pTest, *pHostile, {}, 0 ) != 78 )
        return false;
      pTest->setLastComboActionId( 78 );
      if( CompanionCombat::selectAttack( *pTest, *pHostile, {}, 0 ) != 84 )
        return false;
    }
    if( id == static_cast< int >( Common::ClassJob::Whitemage ) )
    {
      auto mp = pTest->getMaxMp();
      auto healing = pTest->getStatValue( Common::BaseParam::HealingMagicPotency );
      auto piety = pTest->getBonusStat( Common::BaseParam::Piety );
      for( int slot = Common::Head; slot <= Common::Ring2; ++slot )
        gear.getEquipped()->removeItem( slot, false );
      pTest->calculateStats();
      Logger::info( "White mage gear MP {}/{}, piety bonus {}/{}, healing potency {}/{}", mp, pTest->getMaxMp(),
                    piety, pTest->getBonusStat( Common::BaseParam::Piety ), healing,
                    pTest->getStatValue( Common::BaseParam::HealingMagicPotency ) );
      if( mp <= pTest->getMaxMp() || healing <= pTest->getStatValue( Common::BaseParam::HealingMagicPotency ) ||
          piety <= pTest->getBonusStat( Common::BaseParam::Piety ) )
        return false;
    }
    CompanionGear restored;
    if( id == static_cast< int >( Common::ClassJob::Gladiator ) )
    {
      auto pUpgrade = pTest->getEquippedWeapon();
      auto hp = pTest->getMaxHp();
      auto defense = pTest->getStatValue( Common::BaseParam::Defense );
      auto vitality = pTest->getBonusStat( Common::BaseParam::Vitality );
      gear.getEquipped()->removeItem( Common::Body, false );
      pTest->calculateStats();
      if( hp <= pTest->getMaxHp() || defense <= pTest->getStatValue( Common::BaseParam::Defense ) ||
          vitality <= pTest->getBonusStat( Common::BaseParam::Vitality ) )
      {
        Logger::error( "Companion armour did not affect HP, defence and vitality" );
        return false;
      }
      if( !gear.select( *pTest, 1, false ) )
        return false;
      refreshStats( *pTest, gear, false );
      auto pStarter = pTest->getEquippedWeapon();
      if( pStarter->getId() == pUpgrade->getId() || !restored.load( path, 125, 0 ) )
        return false;
      refreshStats( *pTest, restored );
      if( pTest->getEquippedWeapon()->getUId() != pStarter->getUId() || !restored.select( *pTest, 0, false ) )
        return false;
      refreshStats( *pTest, restored );
      if( pTest->getEquippedWeapon()->getUId() != pUpgrade->getUId() || hp != pTest->getMaxHp() )
        return false;
      pTest->setLevel( 1 );
      refreshStats( *pTest, restored );
      if( pTest->getEquippedWeapon()->getUId() != pStarter->getUId() || pTest->getMaxHp() >= hp )
        return false;
    }
    else if( !restored.load( path, 125, 0 ) )
      return false;
    pTest->setLevel( 18 );
    refreshStats( *pTest, restored );
    for( auto item : rewards )
    {
      if( !restored.isUpgrade( *pTest, item ) )
        continue;
      if( !restored.receive( *pTest, item ) || restored.receive( *pTest, item ) )
        return false;
      CompanionGear reloaded;
      if( !reloaded.load( path, 125, 0 ) )
        return false;
      refreshStats( *pTest, reloaded );
      bool equipped = false;
      for( const auto& [ slot, pItem ] : reloaded.getEquipped()->getItemMap() )
        if( pItem && pItem->getId() == item )
          equipped = true;
      if( !equipped )
      {
        Logger::error( "Reward {} for job {} failed to equip after reload", item, id );
        return false;
      }
      ++winners;
      break;
    }
  }
  if( winners < 3 )
    return false;
  Logger::info( "Dungeon upgrades saved and re-equipped for {} jobs", winners );
  Logger::info( "All companion job rotations, gear slots, stats, inventory, upgrades, sync and saved outfits passed" );

  // Sample the real Attack action, including its critical hits and random damage roll.
  for( const auto [ level, base ] : { std::pair{ 1, 4.5f }, { 20, 22.5f }, { 46, 123.75f }, { 48, 139.5f }, { 60, 483.75f } } )
  {
    auto pEnemy = std::make_shared< TestEnemy >( level );
    pEnemy->setTerritoryId( pZone->getGuId() );
    pEnemy->calculateStats();
    Action::Action attack( pEnemy, 7, 0 );
    if( !attack.init() )
      return false;
    auto total = 0u;
    for( size_t i = 0; i < 100; ++i )
    {
      const auto hit = attack.calcDamage( Math::CalcStats::AUTO_ATTACK_POTENCY );
      const auto critical = hit.second == Common::CalcResultType::TypeCriticalDamageHp;
      const auto expected = critical ? base * Math::CalcStats::criticalHitBonus( *pEnemy ) : base;
      if( hit.first < std::floor( expected * 0.95f ) || hit.first > std::floor( expected * 1.05f ) )
      {
        Logger::error( "Unexpected level {} hit {} for base {} (critical {})", level, hit.first, base, critical );
        return false;
      }
      total += hit.first;
    }
    Logger::info( "Level {} BNpc mean raw damage per swing {}", level, total / 100.f );
  }
  auto pCaster = Entity::make_Player();
  pCaster->setClassJob( Common::ClassJob::Conjurer );
  pCaster->setLevel( 60 );
  pCaster->setStatValue( Common::BaseParam::CriticalHit, 354 );
  pCaster->setStatValue( Common::BaseParam::SkillSpeed, 354 );
  pCaster->setStatValue( Common::BaseParam::SpellSpeed, 420 );
  if( Math::CalcStats::criticalHitBonus( *pCaster ) != 1.45f ||
      Math::CalcStats::actionTimeMs( *pCaster, Common::ActionCategory::Spell, 2500 ) != 2470 ||
      Math::CalcStats::actionTimeMs( *pCaster, Common::ActionCategory::Weaponskill, 2500 ) != 2500 ||
      Math::CalcStats::actionTimeMs( *pCaster, Common::ActionCategory::Ability, 30000 ) != 30000 )
    return false;

  {
    using Network::Packets::WorldPackets::Server::RecastGroupPacket;
    Tests::SimulationClock::Scope clock( Common::Util::getTimeMs() );
    auto pReturn = exd.getRow< Excel::Action >( 6 );
    auto pThrust = exd.getRow< Excel::Action >( 75 );
    if( !pReturn || !pThrust )
      return false;
    const auto slot = pThrust->data().RecastGroup - 1;
    const auto returnSlot = pReturn->data().RecastGroup - 1;
    pCaster->setTerritoryId( pZone->getGuId() );
    pCaster->setId( 0x10000009 );
    Action::Action recall( pCaster, 6, 0 );
    recall.setTargetId( pCaster->getId() );
    if( !recall.init() || !recall.hasCastTime() || slot != 57 || returnSlot != 56 )
      return false;
    recall.start();
    clock.advance( 529000 );
    RecastGroupPacket zoneIn( *pCaster );
    if( zoneIn.data().Recast[ returnSlot ] != 529.f || zoneIn.data().RecastMax[ returnSlot ] != 900.f ||
        zoneIn.data().Recast[ slot ] || zoneIn.data().RecastMax[ slot ] )
      return false;
    Logger::info( "Return retained 371 seconds after zoning without locking weaponskills" );

    pCaster->setRecastGroup( slot, 2.47f );
    pCaster->setRecastGroup( 80, 1.f );
    clock.advance( 1000 );
    RecastGroupPacket running( *pCaster );
    if( std::abs( running.data().Recast[ slot ] - 1.f ) > 0.001f || running.data().RecastMax[ slot ] != 2.47f ||
        pCaster->getRecastGroup( 80 ) )
      return false;
    clock.advance( 1470 );
    RecastGroupPacket expired( *pCaster );
    if( expired.data().Recast[ slot ] || expired.data().RecastMax[ slot ] )
      return false;
    pCaster->resetRecastGroups();
    if( pCaster->getRecastGroup( slot ) || pCaster->getRecastGroupsMax()[ slot ] )
      return false;
  }

  auto pUnarmoured = Entity::make_Player();
  pUnarmoured->setClassJob( Common::ClassJob::Gladiator );
  auto pSprite = std::make_shared< TestEnemy >( 58 );
  pUnarmoured->setStatValue( Common::BaseParam::Defense, 0 );
  pUnarmoured->setStatValue( Common::BaseParam::MagicDefense, 0 );
  for( const auto [ level, expected ] : { std::pair{ 60, 200 }, { 57, 200 }, { 56, 225 }, { 55, 240 }, { 54, 265 }, { 53, 300 }, { 52, 345 }, { 51, 400 }, { 50, 400 } } )
  {
    pUnarmoured->setLevel( level );
    if( Math::CalcStats::calcBNpcDamageTaken( *pSprite, *pUnarmoured, 200, 5 ) != expected )
      return false;
  }
  pUnarmoured->setStatValue( Common::BaseParam::Defense, 681 );
  if( Math::CalcStats::calcBNpcDamageTaken( *pSprite, *pUnarmoured, 200, 1 ) != 284 ||
      Math::CalcStats::calcBNpcDamageTaken( *pSprite, *pUnarmoured, 200, 5 ) != 400 )
    return false;
  pUnarmoured->setPos( { 0.f, 0.f, 0.f }, false );
  pUnarmoured->setRot( 0.f );
  pSprite->setPos( pUnarmoured->getForwardVector(), false );
  pUnarmoured->setStatValue( Common::BaseParam::BlockRate, 100 );
  pUnarmoured->setStatValue( Common::BaseParam::BlockStrength, 100 );
  pUnarmoured->setStatValue( Common::BaseParam::Parry, 350 );
  uint32_t damage = 100;
  if( Math::CalcStats::resolvePhysicalHit( *pSprite, *pUnarmoured, damage, 0, 0 ) != Common::TypeGuard || damage >= 100 )
    return false;
  pUnarmoured->setStatValue( Common::BaseParam::BlockRate, 0 );
  damage = 100;
  if( Math::CalcStats::resolvePhysicalHit( *pSprite, *pUnarmoured, damage, 0, 0 ) != Common::TypeParry || damage != 80 )
    return false;
  pUnarmoured->setRot( 3.14f );
  if( Math::CalcStats::resolvePhysicalHit( *pSprite, *pUnarmoured, damage, 0, 0 ) != Common::TypeDamageHp || damage != 80 )
    return false;
  pUnarmoured->setStatValue( Common::BaseParam::HealingMagicPotency, 300 );
  if( Math::CalcStats::calcActionHealing( *pUnarmoured, 50, 40 ).first <= 0 ||
      Math::CalcStats::calcActionHealing( *pUnarmoured, 0, 40 ).first != 0 )
    return false;
  Logger::info( "BNpc action damage, level correction, armour, block, parry and fractional healing passed" );
  pOwner->setClassJob( Common::ClassJob::Gladiator );
  pOwner->setLevel( 20 );
  pOwner->setStatus( Common::ActorStatus::Idle );
  pOwner->resetHp();
  pOwner->removeCondition( Common::PlayerCondition::InCombat );
  if( !testDutyFinder( *pOwner ) )
    return false;
  playerMgr.m_playerMapById.erase( pOwner->getId() );
  partyFolder = original;
  return ok;
}
