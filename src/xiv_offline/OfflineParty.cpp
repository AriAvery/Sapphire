#include "OfflineParty.h"
#include "OfflinePartyInternal.h"
#include "CompanionTactics.h"
#include <Action/Job/Astrologian.h>
#include "LivingWorld.h"
#include "AdventurerLife.h"
#include "OfflineMode.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <utility>

#include <Exd/ExdData.h>
#include <Logging/Logger.h>
#include <Network/CommonActorControl.h>
#include <Network/PacketDef/Zone/ServerZoneDef.h>
#include "OfflineRoster.h"
#include "OfflineGear.h"
#include <Service.h>
#include <Util/Util.h>
#include <Util/UtilMath.h>

#include "Action/Action.h"
#include "Action/AdditionalActions.h"
#include "Action/CommonAction.h"
#include "Action/Job/Dragoon.h"
#include "StatusEffect/StatusEffect.h"
#include "Action/Resurrection.h"
#include "Actor/BNpc.h"
#include "Actor/EventObject.h"
#include "Actor/AreaObject.h"
#include "Actor/Player.h"
#include "CompanionCombat.h"
#include "CompanionCrossClass.h"
#include "Encounter/Encounter.h"
#include "CompanionGear.h"
#include "CompanionNavigation.h"
#include "CompanionReactions.h"
#include "CompanionWarp.h"
#include <DatCategories/InstanceObject.h>
#include "Inventory/Item.h"
#include "Inventory/ItemContainer.h"
#include "Manager/ActionMgr.h"
#include "Manager/PartyMgr.h"
#include "Manager/PlayerMgr.h"
#include "Manager/TerritoryMgr.h"
#include "Manager/FateMgr.h"
#include "Math/CalcStats.h"
#include "Network/PacketWrappers/HudParamPacket.h"
#include "Network/PacketWrappers/ModelEquipPacket.h"
#include "Network/PacketWrappers/MoveActorPacket.h"
#include "Network/PacketWrappers/PlayerSpawnPacket.h"
#include "Network/Util/PacketUtil.h"
#include "Territory/Dungeon.h"
#include "Territory/InstanceContent.h"
#include "Territory/InstanceObjectCache.h"
#include "Territory/Territory.h"
#include "WorldServer.h"

using namespace Sapphire;
using namespace Sapphire::World;
using namespace Sapphire::World::OfflinePartyDetail;
using namespace Sapphire::Network::Packets::WorldPackets::Server;

namespace fs = std::filesystem;

namespace Sapphire::World::OfflinePartyDetail
{
  static bool summonSpell( uint32_t action )
  {
    return action == 165 || action == 180;
  }

  void Companion::cancelCast()
  {
    if( !pActor )
      return;
    if( auto pAction = pActor->getCurrentAction() )
    {
      // A pull or dodge can cancel preparation before any resources are spent.
      if( buffStatus || summonSpell( pAction->getId() ) )
      {
        recasts.erase( pAction->getActionData()->data().RecastGroup );
        buffStatus = 0;
        buffPendingUntil = 0;
      }
      pAction->interrupt();
      pActor->setCurrentAction( nullptr );
    }
  }

  void Companion::leaveCombat()
  {
    if( !pActor )
      return;
    knockbackUntil = 0;
    pAttackTarget.reset();
    cancelCast();
    if( pActor->summon().kind() )
      pActor->summon().dismiss( *pActor );
    for( const auto& pEnemy : pActor->getHateList() )
    {
      if( pEnemy && pEnemy->isBattleNpc() )
        pEnemy->getAsBNpc()->deaggro( pActor );
    }
    pActor->setAutoattack( false );
    pActor->removeCondition( Common::PlayerCondition::InCombat );
    pActor->setStance( Common::Stance::Passive );
    pActor->setTargetId( Common::INVALID_GAME_OBJECT_ID64 );
    shield = 0;
  }

  void Companion::finishDeparture( Entity::Player& owner, uint32_t actorId )
  {
    if( !departureUntil )
      return;
    owner.freePlayerSpawnId( actorId );
    departureUntil = 0;
  }

  void Companion::detach()
  {
    leaveCombat();
    if( pActor )
      pActor->clearInRangeSet();
  }

  void Companion::clearEffects()
  {
    // Self buffs such as Umbral Ice retain a reference to their caster.
    if( pActor )
    {
      while( !pActor->getStatusEffectMap().empty() )
      {
        pActor->removeStatusEffect( pActor->getStatusEffectMap().begin()->first, Entity::StatusRemoval::Silent );
      }
    }
  }

  // Script DLLs also link world. A private map in each module makes a
  // script-created boss reject companion enmity and miss them with AoEs.
  // The host initializes this service before loading the scripts.
  PartyRosters& rosters = []() -> PartyRosters& {
    using Registry = Common::Service< PartyRosters >;
    if( Registry::empty() )
      Registry::set();
    return Registry::ref();
  }();
  const bool enabled = Common::isOfflineSession();
  std::string partyFolder = "../../../local/party/";

  const char* loginMessage( const OfflineRoster::Lineup& lineup )
  {
    if( std::none_of( lineup.begin(), lineup.end(), []( const auto& member ) { return member.job != 0; } ) )
      return "No virtual party is configured for this character. Add companions on the launcher's Party page, "
             "then type !vparty call in Say. Use !vparty help for all commands.";

    return "In Say, use !vparty call to summon all companions or !vparty light and !vparty full for saved lineups. "
           "Use !vparty list to see slots, !vparty dismiss to send companions home, and !vparty help for more.";
  }

  auto& getExdData()
  {
    return Common::Service< Data::ExdData >::ref();
  }

  auto& getPartyMgr()
  {
    return Common::Service< Manager::PartyMgr >::ref();
  }

  auto& getWorldServer()
  {
    return Common::Service< WorldServer >::ref();
  }

  std::shared_ptr< MoveActorPacket > moveCompanion( Entity::Player& member, const Common::Vector3& dest, float speed )
  {
    const auto& pos = member.getPos();
    if( std::hypot( dest.x - pos.x, dest.z - pos.z ) > 0.01f )
    {
      const auto turn = std::atan2( dest.x - pos.x, dest.z - pos.z ) - member.getRot();
      const auto heading = member.getRot() + std::remainder( turn, 2.f * PI ) * 0.72f;
      member.setRot( std::remainder( heading, 2.f * PI ) );
    }

    // Player::setPos broadcasts a warp even with spatial updates disabled.
    // Only send ActorMove so the client can interpolate from the previous point.
    member.Chara::setPos( dest, false );
    const auto gait = speed < 3.1f ? Common::MoveType::Walking : Common::MoveType::Running;
    const auto pace = static_cast< uint8_t >( std::clamp( std::lround( speed * 10.f ), 0L, 255L ) );
    return std::make_shared< MoveActorPacket >( member, 0x7f, gait, 0, pace );
  }

  // Use a wide intermediate for high HP values and allow partially initialized actors.
  int getHpPercent( const Entity::Chara& chara )
  {
    return chara.getMaxHp() ? static_cast< int >( 100ULL * chara.getHp() / chara.getMaxHp() ) : 100;
  }

  constexpr uint16_t stoneskin = 129;

  // The configurable Guard tactic uses the Stoneskin animation with its own short shield.
  class GuardAction : public Action::Action
  {
  public:
    GuardAction( Entity::PlayerPtr pMember, Entity::PlayerPtr pOwner ) :
      Action( pMember, stoneskin, 0 )
    {
      m_pTarget = pOwner;
      setTargetId( pOwner->getId() );
      setPos( pOwner->getPos() );
      setRot( pMember->getRot() );
    }

    void onStart() override
    {
    }

    void execute() override
    {
      if( !consumeResources() )
      {
        interrupt();
        return;
      }

      auto pMember = m_pSource->getAsPlayer();
      pMember->setLastActionTick( 0 );
      pMember->removeCondition( Common::PlayerCondition::Casting );
      getActionResultBuilder()->sendActionResults( { m_pTarget } );
    }
  };

  uint16_t getAreaHeal( Common::ClassJob job )
  {
    switch( job )
    {
      case Common::ClassJob::Conjurer:
      case Common::ClassJob::Whitemage:
        return 124;// Medica
      case Common::ClassJob::Scholar:
        return 186;// Succor
      case Common::ClassJob::Astrologian:
        return 3600;// Helios
      default:
        return 0;
    }
  }

  uint16_t getHealAction( Common::ClassJob job )
  {
    switch( job )
    {
      case Common::ClassJob::Astrologian:
        return 3594; // Benefic
      case Common::ClassJob::Scholar:
      case Common::ClassJob::Arcanist:
      case Common::ClassJob::Summoner:
      case Common::ClassJob::Blackmage:
      case Common::ClassJob::Thaumaturge:
        return 190; // Physick
      default:
        return 120; // Cure
    }
  }

  bool inActionRange( const Entity::Player& member, const Entity::Chara& target, float reach,
                      const CompanionNavigation& navigation )
  {
    return target.isAlive() && target.getTerritoryId() == member.getTerritoryId() &&
           target.getBoundEncounterId() == member.getBoundEncounterId() &&
           Common::Util::distance( member.getPos(), target.getPos() ) <=
                   reach + ( target.isBattleNpc() ? target.getRadius() : 0.f ) &&
           ( &member == &target || navigation.hasLineOfSight( member.getPos(), target.getPos(), target.getId() ) );
  }

  uint16_t selectPetAction( const Companion& companion, const Entity::BNpcPtr& enemy, size_t engaged,
                            uint64_t tick, uint64_t& target )
  {
    using Pet = Entity::SummonedPet;
    auto& player = *companion.pActor;
    auto& summon = player.summon();
    const auto ready = [&]( uint16_t id ) {
      return CompanionCombat::ready( player, id, companion.recasts, tick );
    };
    if( player.getClass() == Common::ClassJob::Machinist )
    {
      if( !Pet::select( player, 2864 ) )
        return 0;
      // Keep a working turret in place. Replace it only after the pack moves
      // out of reach, and only when deployment is available again.
      auto turret = summon.actor( player );
      if( turret && Common::Util::distance( turret->getPos(), enemy->getPos() ) <=
                    ( summon.kind() == Pet::Rook ? 40.f : 6.f ) + enemy->getRadius() )
      {
        if( !ready( 2885 ) )
          return 0;
        target = player.getId();
        return 2885; // Hypercharge
      }
      if( engaged >= 3 && Pet::select( player, 2865 ) && ready( 2865 ) &&
          Action::Dragoon::destination( player, enemy->getPos(), 25.f ) )
        return 2865; // Bishop at the pack
      if( ready( 2864 ) && Action::Dragoon::destination( player, player.getPos(), 25.f ) )
        return 2864; // Rook at the machinist
      return 0;
    }
    if( summon.kind() )
    {
      auto pet = summon.actor( player );
      for( uint16_t id : { 176, 183, 184 } ) // Rouse, Spur, Enkindle
      {
        auto aim = id == 184 ? enemy : pet;
        if( ready( id ) && summon.canCast( player, id, aim ) )
        {
          target = aim->getId();
          return id;
        }
      }
    }
    return 0;
  }

  struct PartyBuff {
    uint16_t action = 0;
    uint16_t status = 0;
    Entity::PlayerPtr target;
  };

  PartyBuff selectPartyBuff( const Roster& state, Entity::Player& owner, size_t index, uint64_t tick, bool fighting )
  {
    using Common::ClassJob;
    const auto& companion = state.companions[ index ];
    const auto& caster = companion.pActor;
    const auto job = caster->getClass();
    const auto ready = [&]( uint16_t id ) {
      return CompanionCombat::ready( *caster, id, companion.recasts, tick );
    };
    const auto pending = [&]( uint16_t status, uint16_t action ) {
      if( auto cast = owner.getCurrentAction(); cast && cast->getId() == action )
        return true;
      // Reserve the effect through the delay between cast completion and impact.
      for( const auto& other : state.companions )
        if( other.visible && other.buffStatus == status && other.pActor && other.pActor->isAlive() &&
            ( other.pActor->hasAction() || tick < other.buffPendingUntil ) )
          return true;
      return false;
    };
    const auto nearby = [&]( const Entity::PlayerPtr& ally, float radius ) {
      return ally && ally->getPartyId() == state.party &&
             inActionRange( *caster, *ally, radius, *state.pNavigation ) && caster->canResolveAction( *ally );
    };
    const auto leader = owner.getAsPlayer();
    const auto anyAlly = [&]( float radius, auto matches ) {
      if( nearby( leader, radius ) && matches( leader ) )
        return true;
      for( const auto& other : state.companions )
        if( other.visible && nearby( other.pActor, radius ) && matches( other.pActor ) )
          return true;
      return false;
    };

    // Use the ordinary cast and deferred impact path, including MP and interruption.
    if( ( job == ClassJob::Arcanist || job == ClassJob::Summoner || job == ClassJob::Scholar ) &&
        !caster->summon().kind() && !caster->hasStatusEffect( 791 ) && tick >= companion.buffPendingUntil )
    {
      const auto level = caster->getEffectiveLevel();
      const uint16_t spell = job == ClassJob::Summoner && level >= 30 && level < 45 ? 180 : 165;
      if( Entity::SummonedPet::select( *caster, spell ) && ready( spell ) )
        return { spell, 0, caster };
    }

    if( fighting )
    {
      if( job == ClassJob::Astrologian && caster->getEffectiveLevel() >= 30 &&
          ( caster->hasStatusEffect( 839 ) || caster->hasStatusEffect( 840 ) ) )
      {
        // Only draw or play on an attack turn. Healing, raising and cleansing
        // have already taken priority. Select from living party members in sight.
        const auto card = Action::Astrologian::resolve( *caster, 3590 );
        if( card == 3590 && ready( 3590 ) && Action::Astrologian::canUse( *caster, 3590, caster ) )
          return { 3590, 0, caster };
        if( card >= 4401 && card <= 4406 && ready( card ) )
        {
          Entity::PlayerPtr best;
          int priority = -1;
          anyAlly( 30.f, [&]( const auto& ally ) {
            if( !Action::Astrologian::canUse( *caster, card, ally ) ) return false;
            const auto role = ally->getRole();
            int score = role != Common::Role::Healer && role != Common::Role::Tank ? 2 : 1;
            if( card == 4402 ) score = role == Common::Role::Tank ? 3 : 1; // Bole
            if( card == 4405 ) score = ally->getMaxMp() ? 100 - 100 * ally->getMp() / ally->getMaxMp() : 0;
            if( card == 4406 ) score = OfflineRoster::isCaster( static_cast< int >( ally->getClass() ) )
                                          ? 0 : 1 + ( 1000 - ally->getTp() ) / 10;
            if( score > priority )
            {
              best = ally;
              priority = score;
            }
            return false;
          } );
          if( best ) return { static_cast< uint16_t >( card ), 0, best };
        }
      }
      if( CompanionCombat::borrowedReady( *caster, 175, companion.recasts, tick ) && !pending( 185, 175 ) )
      {
        Entity::PlayerPtr tank;
        anyAlly( 25.f, [&]( const auto& ally ) {
          if( ally == caster || ally->getRole() != Common::Role::Tank || ally->hasStatusEffect( 185 ) ||
              ally->getActorIdToHateSlotMap().empty() )
            return false;
          tank = ally;
          return true;
        } );
        if( tank ) return { 175, 185, tank }; // Eye for an Eye
      }
      if( job == ClassJob::Dragoon && ready( 3557 ) && !pending( 786, 3557 ) &&
          nearby( leader, 15.f ) && !owner.hasStatusEffect( 786 ) && !caster->hasStatusEffect( 786 ) )
        return { 3557, 786, caster }; // Battle Litany
      if( ready( 65 ) && Action::AdditionalActions::canUse( *caster, 65 ) &&
          !pending( 102, 65 ) && !caster->hasStatusEffect( 102 ) )
      {
        const auto wounded = []( const auto& ally ) {
          return getHpPercent( *ally ) < 75 && !ally->hasStatusEffect( 102 );
        };
        // A borrowed Mantra grants 5%. Leave the window for a ready
        // Pugilist or Monk with Enhanced Mantra (20%) in healing range.
        const auto enhanced = [&]( const Companion& other ) {
          auto monk = other.pActor;
          return other.visible && monk && monk != caster && monk->isAlive() && !monk->hasAction() &&
                 ( monk->getClass() == ClassJob::Monk || monk->getClass() == ClassJob::Pugilist ) &&
                 monk->getEffectiveLevel() >= 48 && tick >= other.nextAction &&
                 !monk->hasStatusEffect( 102 ) && CompanionCombat::ready( *monk, 65, other.recasts, tick ) &&
                 anyAlly( 7.f, [&]( const auto& ally ) {
                   return wounded( ally ) && inActionRange( *monk, *ally, 7.f, *state.pNavigation );
                 } );
        };
        if( anyAlly( 7.f, wounded ) && ( job == ClassJob::Pugilist || job == ClassJob::Monk ||
            std::none_of( state.companions.begin(), state.companions.end(), enhanced ) ) )
          return { 65, 102, caster };
      }
      return {};
    }

    if( job == ClassJob::Archer || job == ClassJob::Bard )
    {
      if( !caster->hasStatusEffect( Action::SwiftsongAura ) && ready( Action::Swiftsong ) &&
          !pending( Action::SwiftsongAura, Action::Swiftsong ) && nearby( leader, 20.f ) &&
          !anyAlly( 20.f, []( const auto& ally ) {
            return ally->hasStatusEffect( Action::SwiftsongAura ) || ally->hasStatusEffect( Action::SwiftsongStatus );
          } ) )
        return { Action::Swiftsong, Action::SwiftsongAura, caster };
      return {};
    }

    const bool conjurer = job == ClassJob::Conjurer || job == ClassJob::Whitemage;
    if( !conjurer && !CompanionCombat::borrowedReady( *caster, Action::Protect, companion.recasts, tick ) )
      return {};
    // Leave time and MP for recovery between pulls, especially after a KO.
    if( !ready( Action::Protect ) || !nearby( leader, 15.f ) || getHpPercent( owner ) < 70 )
      return {};
    for( const auto& other : state.companions )
      if( other.visible && other.pActor && ( !other.pActor->isAlive() || getHpPercent( *other.pActor ) < 70 ) )
        return {};

    const auto refreshAt = Common::Util::getTimeMs() + 10000;
    const auto missing = [&]( const Entity::PlayerPtr& ally, uint16_t status ) {
      auto effect = ally->getStatusEffectById( status );
      return !effect || ( effect->getDuration() && effect->getStartTimeMs() + effect->getDuration() <= refreshAt );
    };
    if( !pending( Action::ProtectCnjStatus, Action::Protect ) && anyAlly( 15.f, [&]( const auto& ally ) {
          return missing( ally, Action::ProtectCnjStatus ) && missing( ally, 147 ) && missing( ally, 417 );
        } ) )
      return { Action::Protect, Action::ProtectCnjStatus, caster };

    if( ( !conjurer && !Action::AdditionalActions::canUse( *caster, stoneskin ) ) ||
        caster->getMp() * 4 < caster->getMaxMp() * 3 || !ready( stoneskin ) || pending( 151, stoneskin ) || pending( 151, 191 ) )
      return {};
    Entity::PlayerPtr first;
    const bool multiple = anyAlly( 15.f, [&]( const auto& ally ) {
      if( !missing( ally, 151 ) )
        return false;
      if( first )
        return true;
      first = ally;
      return false;
    } );
    if( multiple && conjurer && ready( 191 ) )
      return { 191, 151, caster }; // Stoneskin II
    if( first )
      return { stoneskin, 151, first };
    return {};
  }

  struct HealingTarget {
    Entity::PlayerPtr pAlly;
    int hp = 100;
    uint16_t areaHeal = 0;
  };

  HealingTarget selectHealTarget( const Roster& state, Entity::Player& owner, size_t index, uint64_t tick )
  {
    HealingTarget result{ owner.getAsPlayer() };
    const auto& member = state.lineup[ index ];
    const auto& companion = state.companions[ index ];
    const auto& pMember = companion.pActor;
    if( state.travel != TravelMode::Follow || std::none_of( member.rules.begin(), member.rules.end(), []( const auto& rule ) {
          return ( rule.condition >= OfflineRoster::PartyCritical && rule.condition <= OfflineRoster::PartyHurt ) ||
                 rule.action == OfflineRoster::HealParty;
        } ) )
      return result;

    auto spell = getAreaHeal( pMember->getClass() );
    const auto ready = [&]( uint16_t action ) {
      return CompanionCombat::ready( *pMember, action, companion.recasts, tick );
    };
    if( pMember->getClass() == Common::ClassJob::Scholar && !pMember->hasStatusEffect( 166 ) && ready( 3583 ) )
      spell = 3583; // Indomitability does not need Succor's MP or GCD.
    if( pMember->getClass() == Common::ClassJob::Whitemage && pMember->isInCombat() && ready( 3571 ) )
      spell = 3571; // Assize restores MP and heals around the caster.
    auto pSpell = spell && ready( spell ) ? getExdData().getRow< Excel::Action >( spell ) : nullptr;
    const float radius = pSpell ? pSpell->data().EffectRange : 0.f;
    int wounded = 0;
    auto consider = [ & ]( const Entity::PlayerPtr& pAlly ) {
      const auto hp = getHpPercent( *pAlly );
      if( hp >= 100 || !pAlly->isAlive() || pAlly->getPartyId() != state.party )
        return;
      // An ally dodging across the arena may need the healer to move first.
      // Don't chase anyone left behind in a different room.
      if( companion.visible && pAlly.get() != &owner &&
          Common::Util::distance( owner.getPos(), pAlly->getPos() ) > 30.f )
        return;
      // Even a small deficit can turn Siren Song into a charm. Keep critical allies first.
      const auto urgency = owner.getTerritoryTypeId() == 160 && pAlly->hasStatusEffect( 370 ) && hp > 35 ? 35 : hp;
      if( urgency < result.hp )
      {
        result.hp = urgency;
        result.pAlly = pAlly;
      }
      if( radius && hp < 70 && Common::Util::distance( pMember->getPos(), pAlly->getPos() ) <= radius )
        ++wounded;
    };
    consider( owner.getAsPlayer() );
    for( const auto& ally : state.companions )
    {
      if( ally.visible && ally.pActor )
        consider( ally.pActor );
    }
    // Keep an instant rescue on a critical ally. Without one, a group cast
    // still reaches both wounded targets in the time a basic heal would take.
    const auto rescue = result.hp < 35 ?
      CompanionCombat::singleHeal( *pMember, *result.pAlly, result.hp, pMember->isInCombat(),
                                   companion.recasts, tick, 0 ) : 0;
    const bool instant = rescue == 140 || rescue == 3570 || rescue == 189 || rescue == 3614;
    if( !instant && wounded >= 2 && Common::Util::distance( pMember->getPos(), result.pAlly->getPos() ) <= radius )
    {
      result.areaHeal = spell;
      result.pAlly = pMember;
    }
    return result;
  }

  // Snapshot active mechanics once per party update. Only one damage dealer
  // leaves the group for a device, and a player can still use it first.
  struct EncounterPlan
  {
    bool onPlatform{ false };
    bool cleansingDoom{ false };
    bool cleansingVale{ false };
    using Region = CompanionNavigation::Region;
    std::vector< Region > regions;
    std::vector< Encounter::EncounterPtr > encounters;
    std::vector< std::weak_ptr< Action::Action > > hazards;
    Encounter::EncounterPtr pDeviceEncounter;
    World::Dungeon* lampRoom{ nullptr };
    Entity::EventObjectPtr pDevice;

    void collect( const Roster& state, const Entity::Player& owner )
    {
      auto pZone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByGuId( state.territory );
      auto pInstance = pZone ? pZone->getAsInstanceContent() : nullptr;
      if( !pInstance )
        return;

      const auto add = [ & ]( const Encounter::EncounterPtr& pEncounter ) {
        if( !pEncounter || pEncounter->getStatus() != Encounter::EncounterStatus::ACTIVE ||
            std::find( encounters.begin(), encounters.end(), pEncounter ) != encounters.end() )
          return;

        encounters.push_back( pEncounter );
        if( pInstance->getInstanceContentId() == 21 )
        {
          if( auto beast = pEncounter->getBNpc( 4600223 ); beast && beast->getCurrentAction() &&
              beast->getCurrentAction()->getId() == 2099 )
          {
            // Reserve the first orb for the leader. Each remaining orb can protect one companion.
            unsigned slot = 0;
            for( const auto& member : state.companions )
            {
              auto player = member.pActor;
              if( !player || !player->isAlive() || ++slot > 3 || player->hasStatusEffect( 476 ) )
                continue;
              auto orb = pInstance->getEObjByName( "Shadowyorb_" + std::to_string( slot ) );
              if( orb && !pEncounter->activateDevice( orb->getName(), player.get() ) )
                regions.push_back( { Region::Rule::StayInside, orb->getPos(), 2.8f, 0, {}, player->getId() } );
            }
          }
        }
        if( pInstance->getInstanceContentId() == 26 )
        {
          if( auto sand = pEncounter->getBNpc( 70002608 ) )
            regions.push_back( { Region::Rule::StayOutside, sand->getPos(), 8.6f } );
          if( pEncounter->getBNpc( 4893332 ) || pEncounter->getBNpc( 4893336 ) || pEncounter->getBNpc( 4893337 ) )
            regions.push_back( { Region::Rule::StayInside, pEncounter->getPos(), 15.f } );
          for( unsigned i = 0; i < 3; ++i )
            if( auto mummy = pEncounter->getBNpc( 70002620 + i ) )
              regions.push_back( { Region::Rule::StayOutside, mummy->getPos(), 3.f } );
        }
        if( pInstance->getInstanceContentId() == 28 )
        {
          // Keep the two ranged companions within Esuna range of each
          // other, even when they take opposite sides of the boss.
          if( auto lobster = pEncounter->getBNpc( 4887906 ) )
          {
            regions.push_back( { Region::Rule::StayInside, lobster->getPos(), 11.f } );
            // Spread ranged players so overlapping five-yalm Aqua Balls
            // do not stack multiple Slime effects on the same ally.
            for( const auto& member : state.companions )
            {
              auto player = member.pActor;
              if( !member.visible || !player || !player->isAlive() ||
                  !OfflineRoster::isRanged( static_cast< int >( player->getClass() ) ) )
                continue;
              regions.push_back( { Region::Rule::StayOutside, owner.getPos(), 5.6f, 0, {}, player->getId() } );
              for( const auto& ally : state.companions )
                if( ally.visible && ally.pActor && ally.pActor->isAlive() && ally.pActor != player )
                  regions.push_back( { Region::Rule::StayOutside, ally.pActor->getPos(), 5.6f, 0, {}, player->getId() } );
            }
          }
          else if( pEncounter->getBNpc( 4888017 ) )
            // Scuttle moves Madison. Anchor the party to the room so a
            // sequence of charges cannot lead the tank into the corridor.
            regions.push_back( { Region::Rule::StayInside, pEncounter->getPos(), 12.f } );
        }
        if( pInstance->getInstanceContentId() == 27 )
        {
          for( const auto& member : state.companions )
            if( member.pActor )
              if( auto goal = pEncounter->snowcloakGoal( member.pActor->getId() ) )
                regions.push_back( { Region::Rule::StayInside, *goal, 1.2f, 0, {}, member.pActor->getId() } );
          const bool boss = pEncounter->getBNpc( 70002743 ) || pEncounter->getBNpc( 70002727 ) || pEncounter->getBNpc( 70002712 );
          const float radius = pEncounter->getBNpc( 70002712 ) ? 11.f : boss ? 16.f : 10.f;
          regions.push_back( { Region::Rule::StayInside, pEncounter->getPos(), radius } );
        }
        if( pInstance->getInstanceContentId() == 25 && pEncounter->getBNpc( 9250003 ) )
          regions.push_back( { Region::Rule::StayInside, pEncounter->getPos(), 16.f } );
        if( pInstance->getInstanceContentId() == 25 && pEncounter->getBNpc( 9250001 ) )
          regions.push_back( { Region::Rule::StayInside, pEncounter->getPos(), 14.f } );
        if( pInstance->getInstanceContentId() == 25 && pEncounter->getBNpc( 9250002 ) )
        {
          // Leave the near-left gun for the owner. Never shoot into Diamondback.
          unsigned slot = 0;
          for( const auto& member : state.companions )
          {
            if( !member.pActor || ++slot > 3 )
              continue;
            if( auto gun = pEncounter->getBNpc( 9250030 + slot ) )
            {
              regions.push_back( { Region::Rule::StayInside, gun->getPos(), 3.f, 0, {}, member.pActor->getId() } );
              if( !pEncounter->getBNpc( 9250002 )->hasStatusEffect( 529 ) )
                pEncounter->fireBertha( slot, *member.pActor );
            }
          }
        }
        if( pInstance->getInstanceContentId() == 24 )
        {
          for( const auto& member : state.companions )
            if( member.pActor )
              if( auto goal = pEncounter->tamTaraDestination( member.pActor->getId() ) )
                regions.push_back( { Region::Rule::StayInside, *goal, 1.6f, 0, {}, member.pActor->getId() } );
          if( auto paiyo = pEncounter->getBNpc( 4752989 ) )
            regions.push_back( { Region::Rule::StayInside, paiyo->getPos(), 18.f } );
          if( pEncounter->getBNpc( 4746722 ) )
            regions.push_back( { Region::Rule::StayInside, pEncounter->getPos(), 21.f } );
          if( auto cloud = pEncounter->cloudcover() )
            regions.push_back( { Region::Rule::StayOutside, *cloud, 6.4f } );
          if( auto edda = pEncounter->getBNpc( 4753365 ) )
          {
            // The long Desolation lanes extend into the entrance corridor.
            // Dodge between the portals without dragging Avere out of the arena.
            regions.push_back( { Region::Rule::StayInside, edda->getPos(), 16.f } );
            regions.push_back( { Region::Rule::StayOutside, edda->getPos(), 3.8f } );
          }
        }
        if( pInstance->getInstanceContentId() == 23 && pEncounter->getBNpc( 4685199 ) )
        {
          if( !pEncounter->hullbreakerShelter( 0 ) )
            for( auto layout : { 4725425, 70002302, 70002303, 70002304 } )
              if( auto bubble = pEncounter->getBNpc( layout ); bubble && !bubble->hasFlag( Entity::Invisible ) )
                regions.push_back( { Region::Rule::StayOutside, bubble->getPos(), 2.4f } );
          unsigned slot = 0;
          for( const auto& member : state.companions )
          {
            auto shelter = pEncounter->hullbreakerShelter( ++slot );
            if( shelter && member.pActor && !member.pActor->hasStatusEffect( 486 ) )
              regions.push_back( { Region::Rule::StayInside, *shelter, 1.4f, 0, {}, member.pActor->getId() } );
          }
        }
        if( pInstance->getInstanceContentId() == 22 )
        {
          if( auto pool = pEncounter->getBNpc( 4618278 ); pool && !pool->hasFlag( Entity::Invisible ) )
            regions.push_back( { Region::Rule::StayOutside, pool->getPos(), 6.2f } );
          if( auto orb = pEncounter->getBNpc( 4617314 ); orb && !pEncounter->getAvailableDevice() )
            regions.push_back( { Region::Rule::StayOutside, orb->getPos(), 8.2f } );
        }
        // The Waymaker's fixed splash is not a cast bar. Stay beyond its
        // six-yalm radius while the fuse burns without leaving the arena.
        if( pInstance->getInstanceContentId() == 18 )
          if( auto bomb = pEncounter->getBNpc( 4498690 ); bomb && bomb->isAlive() )
            regions.push_back( { Region::Rule::StayOutside, bomb->getPos(), 6.5f } );
        if( pInstance->getInstanceContentId() == 17 )
          if( auto siren = pEncounter->getBNpc( 4378135 ); siren && siren->hasFlag( Entity::Invisible ) )
            regions.push_back( { Region::Rule::StayInside, pEncounter->getPos(), 4.f } );
        if( pInstance->getInstanceContentId() == 12 )
          if( auto orb = pEncounter->getBNpc( 4272333 ); orb && orb->isAlive() )
            regions.push_back( { Region::Rule::StayOutside, orb->getPos(), 7.5f } );
        onPlatform |= pEncounter->hasPlatform();
        if( const auto radius = pEncounter->getSafeRadius(); radius > 0.f )
        {
          // Leave room for steering overshoot and for a sideways dodge.
          const auto margin = pEncounter->hasPlatform() ? 2.f : 0.f;
          regions.push_back( { Region::Rule::StayInside, pEncounter->getArenaCenter(), std::max( 1.f, radius - margin ) } );
        }
        else if( pEncounter->isLocked() && pEncounter->hasPolygonArena() )
          regions.push_back( { Region::Rule::StayInside, pEncounter->getArenaCenter(), 0.f, 0,
            [ arena = std::weak_ptr< Encounter::Encounter >( pEncounter ) ]( const Common::Vector3& p ) {
              auto encounter = arena.lock();
              return !encounter || encounter->isPositionInside( p );
            } } );

        auto pObject = pEncounter->getAvailableDevice();
        if( !pDevice && pObject && ( pInstance->getInstanceContentId() == 21 || pInstance->getInstanceContentId() == 22 ||
                                    pInstance->getInstanceContentId() == 23 ||
                                    Common::Util::distance( owner.getPos(), pObject->getPos() ) <= 30.f ) )
        {
          pDeviceEncounter = pEncounter;
          pDevice = pObject;
        }
      };
      if( auto dungeon = pInstance->getActiveDungeon() )
      {
        if( pInstance->getInstanceContentId() == 5 )
          for( const auto& member : state.companions )
            if( member.pActor )
              if( auto fruit = dungeon->cleansingFruit( *member.pActor ) )
              {
                cleansingVale = true;
                regions.push_back( { Region::Rule::StayInside, fruit->getPos(), 2.4f, 0, {}, member.pActor->getId() } );
              }
        if( const auto& point = dungeon->partyDestination() )
        {
          const bool qarn = pInstance->getInstanceContentId() == 9;
          if( qarn && pInstance->getActiveBNpcByLayoutId( 4002742 ) )
          {
            cleansingDoom = true;
            for( const auto& member : state.companions )
              if( member.pActor && member.pActor->hasStatusEffect( 210 ) )
                regions.push_back( { Region::Rule::StayInside, *point, 2.9f, 0, {}, member.pActor->getId() } );
          }
          else if( pInstance->getInstanceContentId() == 13 && pInstance->getActiveBNpcByLayoutId( 70001301 ) )
          {
            // Lights can be farther apart than the local dodge search. Give
            // each companion an explicit destination deep enough in the veil
            // that an Eye stopping at melee range is also inside.
            for( const auto& member : state.companions )
              if( member.pActor )
                regions.push_back( { Region::Rule::StayInside, *point, 3.5f, 0, {}, member.pActor->getId() } );
          }
          else
            regions.push_back( { Region::Rule::StayInside, *point, qarn ? 2.9f : 1.8f } );
        }
        for( const auto& pool : dungeon->toxicPools() )
          regions.push_back( { Region::Rule::StayOutside, pool.actor->getPos(), 6.5f } );
        if( !dungeon->toxicPools().empty() )
        {
          if( auto pAiatar = pInstance->getActiveBNpcByLayoutId( 3977791 ) )
          {
            if( auto pTarget = pAiatar->hateListGetHighest() )
            {
              const auto radius = 6.5f + pAiatar->getCombatRange() + pAiatar->getNaviTargetReachedDistance() +
                                  pTarget->getRadius();
              for( const auto& pool : dungeon->toxicPools() )
                regions.push_back( { Region::Rule::StayOutside, pool.actor->getPos(), radius, 0, {}, pTarget->getId() } );
            }
          }
        }
        for( const auto& pool : dungeon->firebombs() )
          regions.push_back( { Region::Rule::StayOutside, pool.actor->getPos(), 4.5f } );
        // The text warning precedes the visible two-second cast. Melee
        // companions need the head start to leave the 15-yalm circle.
        if( auto strike = dungeon->missileWarning() )
          regions.push_back( { Region::Rule::StayOutside, *strike, 15.5f } );
        for( const auto& pool : dungeon->icePools() )
          regions.push_back( { Region::Rule::StayOutside, pool.actor->getPos(), 5.5f } );
        if( const auto& pillar = dungeon->sandPillar() )
          regions.push_back( { Region::Rule::StayOutside, *pillar, 5.5f } );
        if( const auto& breach = dungeon->earthbreak() )
          regions.push_back( { Region::Rule::StayOutside, *breach, 15.5f } );
        if( auto lamp = dungeon->nearestLamp( owner.getPos() ) )
        {
          pDevice = lamp;
          lampRoom = &pInstance->getDungeon();
        }
      }
      add( pInstance->getControllerEncounter() );
      for( const auto& [ name, pEncounter ] : pInstance->getEncounters() )
        add( pEncounter );
    }

    bool isCaptive( const Entity::Player& member ) const
    {
      return std::any_of( encounters.begin(), encounters.end(), [ & ]( const auto& pEncounter ) {
        return pEncounter->isCaptive( member );
      } );
    }

    void considerCast( const Roster& state, Entity::Player& owner, const Entity::BNpc& source,
                       const Action::ActionPtr& pAction )
    {
      if( !pAction || pAction->isInterrupted() || !pAction->hasCastTime() )
        return;

      for( const auto& pEncounter : encounters )
      {
        const auto instruction = pEncounter->getPartyInstruction( source, pAction->getId() );
        if( instruction.response == Encounter::PartyResponse::None )
          continue;
        if( instruction.response == Encounter::PartyResponse::Cover )
        {
          regions.push_back( { Region::Rule::BreakSight, source.getPos(), 0.f } );
          return;
        }

        // Follow the marked party member, including actors outside the territory cell list.
        const auto target = pAction->getTargetId();
        auto pMarked = owner.getId() == target ? owner.getAsPlayer() : nullptr;
        for( const auto& other : state.companions )
          if( other.visible && other.pActor && other.pActor->getId() == target )
            pMarked = other.pActor;
        if( pMarked && pMarked->isAlive() )
        {
          const auto rule = instruction.response == Encounter::PartyResponse::Stack ?
                              Region::Rule::StayInside : Region::Rule::StayOutside;
          regions.push_back( { rule, pMarked->getPos(), instruction.radius, target } );
          return;
        }
      }
      // Lunar Cry is blocked by the remaining icicle, not ordinary terrain.
      if( source.getTerritoryTypeId() == 371 && pAction->getId() == 3103 )
        return;
      if( source.getTerritoryTypeId() == 361 && ( pAction->getId() == 2210 || pAction->getId() == 2218 ) )
      {
        regions.push_back( { Region::Rule::StayInside, source.getPos(), 2.f } );
        return;
      }
      if( source.getTerritoryTypeId() == 363 )
      {
        if( pAction->getId() == 1894 )
        {
          regions.push_back( { Region::Rule::StayInside, source.getPos(), 4.f } );
          return;
        }
        // Room-wide attacks have no safe destination. Let the runner use the gates.
        if( pAction->getId() == 1893 || pAction->getId() == 1884 || pAction->getId() == 1902 )
          return;
      }
      if( source.getTerritoryTypeId() == 360 )
      {
        if( pAction->getId() == 2075 )
        {
          for( const auto& encounter : encounters )
            if( auto mammet = encounter->getBNpc( 4620352 ) )
              regions.push_back( { Region::Rule::StayInside, mammet->getPos(), 4.5f } );
          return;
        }
        if( pAction->getId() == 2099 || pAction->getId() == 2127 )
          return;
      }
      // Only the center is safe during Cadenza. Lunge still uses its line telegraph.
      if( source.getTerritoryTypeId() == 160 && pAction->getId() == 1487 )
      {
        regions.push_back( { Region::Rule::StayInside, source.getPos(), 4.f } );
        return;
      }
      // 100,000 Needles must be broken by damage. There is no safe spot.
      if( source.getTerritoryTypeId() == 367 && pAction->getId() == 3105 )
        return;
      // Geocrush covers the entire platform. Its centre is dangerous, but
      // treating the whole cast as forbidden leaves no path off the rim.
      if( pAction->getId() == 651 )
      {
        regions.push_back( { Region::Rule::StayOutside, source.getPos(), 12.f } );
        return;
      }
      if( pAction->isAreaAttack() )
        hazards.emplace_back( pAction );
    }
  };

  bool isDutyObjective( const Roster& state, const Entity::BNpc& actor )
  {
    if( !state.inDuty )
      return false;

    auto pZone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByGuId( state.territory );
    auto pInstance = pZone ? pZone->getAsInstanceContent() : nullptr;
    if( !pInstance )
      return false;

    if( auto pController = pInstance->getControllerEncounter(); pController && pController->isPriorityTarget( actor ) )
      return true;

    for( const auto& [ name, pEncounter ] : pInstance->getEncounters() )
      if( pEncounter && pEncounter->isPriorityTarget( actor ) )
        return true;
    return false;
  }

  bool engagedWithParty( const Roster& state, Entity::Player& owner, Entity::BNpc& actor, bool incoming = false )
  {
    if( actor.hateListHasActor( owner.getAsChara() ) )
      return true;

    return ( state.inDuty || incoming ) && std::any_of( state.companions.begin(), state.companions.end(), [ & ]( const auto& ally ) {
      return ally.visible && ally.pActor && actor.hateListHasActor( ally.pActor );
    } );
  }

  bool activeTank( const Roster& state, const EncounterPlan& plan, const Entity::CharaPtr& actor )
  {
    auto player = actor ? actor->getAsPlayer() : nullptr;
    if( !player || !player->isAlive() || plan.isCaptive( *player ) )
      return false;
    if( OfflineParty::isCompanion( player->getId() ) )
      return OfflineRoster::effectiveRole( state.lineup[ player->getId() - FIRST_COMPANION_ID ] ) == OfflineRoster::Tank;
    return player->getRole() == Common::Role::Tank;
  }

  // Give each tank one loose enemy. Keep working on it until the tank wins
  // enmity, then reinforce the smallest lead among enemies it already holds.
  struct TankTargets
  {
    std::vector< Entity::BNpcPtr > enemies;
    std::set< uint32_t > assigned;

    Entity::BNpcPtr choose( const Roster& state, const EncounterPlan& plan, const Companion& tank,
                            const Entity::BNpcPtr& selected ) const
    {
      Entity::BNpcPtr loose, held;
      auto previous = tank.pAttackTarget.lock();
      uint32_t smallestLead = UINT32_MAX;
      int priority = -1;
      for( const auto& enemy : enemies )
      {
        if( assigned.count( enemy->getId() ) || !enemy->getCanSwapTarget() )
          continue;
        auto top = enemy->hateListGetHighest();
        if( top == tank.pActor )
        {
          uint32_t runnerUp = 0;
          for( const auto& [ id, entry ] : std::as_const( *enemy ).getHateList() )
            if( id != top->getId() )
              runnerUp = std::max( runnerUp, entry->m_hateAmount );
          const auto lead = enemy->hateListGetValue( top ) - runnerUp;
          if( !held || lead < smallestLead || ( lead == smallestLead && enemy == selected ) )
          {
            held = enemy;
            smallestLead = lead;
          }
          continue;
        }
        if( !top || !top->isPlayer() || activeTank( state, plan, top ) ||
            ( top != state.pOwner.lock() && !OfflineParty::isCompanion( top->getId() ) ) )
          continue;
        const int score = ( top->getRole() == Common::Role::Healer ? 4 : 0 ) +
                          ( enemy == previous ? 2 : 0 ) + ( enemy == selected ? 1 : 0 );
        if( score > priority || ( score == priority && enemy->getId() < loose->getId() ) )
        {
          loose = enemy;
          priority = score;
        }
      }
      return loose ? loose : held;
    }
  };

  uint16_t tankPull( const Companion& tank, Entity::BNpc& enemy, const CompanionNavigation& navigation,
                     uint64_t tick, bool melee )
  {
    auto& member = *tank.pActor;
    auto usable = [&]( uint16_t id ) {
      const auto data = getExdData().getRow< Excel::Action >( id );
      return data && CompanionCombat::ready( member, id, tank.recasts, tick ) &&
             inActionRange( member, enemy, data->data().SelectRange, navigation );
    };
    // Save Provoke for actual enmity deficits, not a one-point sight pull.
    if( enemy.hateListGetHighestValue() > 1 && usable( Action::Provoke ) &&
        Action::AdditionalActions::canUse( member, Action::Provoke ) )
      return Action::Provoke;
    // Finish a high-enmity combo when possible. A low-level tank without
    // Provoke can otherwise use its ranged pull even at point blank.
    if( melee && ( member.getLastComboActionId() || enemy.hateListGetHighestValue() <= 1 ) )
      return 0;
    using Common::ClassJob;
    switch( member.getClass() )
    {
      case ClassJob::Gladiator:
      case ClassJob::Paladin: return usable( 24 ) ? 24 : 0; // Shield Lob
      case ClassJob::Marauder:
      case ClassJob::Warrior: return usable( 46 ) ? 46 : 0; // Tomahawk
      case ClassJob::Darkknight: return usable( 3624 ) ? 3624 : 0; // Unmend
      default: return 0;
    }
  }

  bool isCombatActor( const Roster& state, Entity::Player& owner, Entity::Chara& actor,
                      bool includeDead = false, bool incoming = false )
  {
    if( state.travel != TravelMode::Follow || !state.party || state.party != owner.getPartyId() ||
        ( !includeDead && !actor.isAlive() ) || actor.getTerritoryId() != owner.getTerritoryId() ||
        actor.getBoundEncounterId() != owner.getBoundEncounterId() )
      return false;
    if( actor.isBattleNpc() )
    {
      if( actor.getId() == owner.battleBuddy().actorId() || actor.getId() == owner.summon().actorId() )
        return actor.getAsBNpc()->getBuddyOwner().get() == &owner;
      if( auto master = actor.getAsBNpc()->getBuddyOwner(); master && OfflineParty::isCompanion( master->getId() ) )
        return isCombatActor( state, owner, *master ) && master->summon().actor( *master ).get() == &actor;
      if( !incoming && actor.getAsBNpc()->getBNpcType() == Common::Friendly &&
          actor.getAsBNpc()->hasFlag( Entity::PassiveObject ) )
        return false;
      // Patrols and encounter helpers can cast without acquiring hate.
      // Only include them as incoming sources so party AoEs cannot pull them.
      return owner.isInRangeSet( actor.getAsBNpc() ) &&
             ( ( incoming && ( state.inDuty || owner.getBoundEncounterId() ) && actor.isHostile( owner ) ) ||
               actor.getAsBNpc()->isDungeonHazard() || engagedWithParty( state, owner, *actor.getAsBNpc(), incoming ) ||
               isDutyObjective( state, *actor.getAsBNpc() ) ||
               ( owner.getBoundEncounterId() && actor.getAsBNpc()->getSubActorCount() ) );
    }
    if( !OfflineParty::isCompanion( actor.getId() ) )
      return &actor == &owner;
    const auto& companion = state.companions[ actor.getId() - FIRST_COMPANION_ID ];
    return companion.visible && companion.pActor.get() == &actor && companion.pActor->getPartyId() == state.party &&
           owner.hasSpawnedActor( actor.getId() );
  }

  bool raiseInProgress( const Roster& state, Entity::Player& owner, const Entity::PlayerPtr& target, uint64_t tick,
                        const Companion* except = nullptr )
  {
    const auto casting = [&]( Entity::Player& player ) {
      auto cast = player.getCurrentAction();
      return cast && !cast->isInterrupted() && Action::Resurrection::isSpell( cast->getId() ) &&
             cast->getTargetId() == target->getId();
    };
    return casting( owner ) || std::any_of( state.companions.begin(), state.companions.end(), [&]( const auto& other ) {
      return &other != except && other.pActor && ( casting( *other.pActor ) ||
             ( tick < other.raisePendingUntil && other.pCastTarget.lock() == target ) );
    } );
  }

  Entity::PlayerPtr selectRaiseTarget( const Roster& state, Entity::Player& owner, size_t index, uint64_t tickCount )
  {
    const auto& member = state.lineup[ index ];
    const auto& companion = state.companions[ index ];
    auto& caster = *companion.pActor;
    if( !companion.visible || state.travel != TravelMode::Follow || tickCount < companion.nextAction )
      return nullptr;
    const auto spell = Action::Resurrection::getSpell( caster );
    if( !spell || !CompanionCombat::ready( caster, spell, companion.recasts, tickCount ) )
      return nullptr;

    const auto eligible = [ & ]( const Entity::PlayerPtr& pTarget ) {
      if( !pTarget || !caster.canResolveAction( *pTarget, true ) || !Action::Resurrection::canTarget( caster, *pTarget ) ||
          !state.pNavigation->hasLineOfSight( caster.getPos(), pTarget->getPos(), pTarget->getId() ) )
        return false;
      return !raiseInProgress( state, owner, pTarget, tickCount, &companion );
    };

    // Finish the reserved Swiftcast pair even if the pull ended during
    // animation lock. Recheck range and any new cast by the player first.
    if( tickCount < companion.raisePendingUntil )
    {
      auto target = companion.pCastTarget.lock();
      if( target && eligible( target->getAsPlayer() ) )
        return target->getAsPlayer();
    }

    // Outside combat Resurrection follows the healer's enabled healing rules,
    // including permission to act between pulls.
    if( !caster.isInCombat() )
    {
      const bool enabled = std::any_of( member.rules.begin(), member.rules.end(), [&]( const auto& rule ) {
        return rule.condition != OfflineRoster::Disabled && rule.outsideCombat &&
               ( rule.action == OfflineRoster::Heal || rule.action == OfflineRoster::HealParty );
      } );
      if( OfflineRoster::effectiveRole( member ) != OfflineRoster::Healer || !enabled )
        return nullptr;
    }

    if( eligible( owner.getAsPlayer() ) )
      return owner.getAsPlayer();
    // Finish casts already started, but let KO companions Return between pulls.
    if( !caster.isInCombat() )
      return nullptr;
    for( auto role : { OfflineRoster::Healer, OfflineRoster::Tank, OfflineRoster::Damage } )
    {
      for( size_t i = 0; i < state.companions.size(); ++i )
      {
        const auto& ally = state.companions[ i ];
        if( ally.visible && OfflineRoster::effectiveRole( state.lineup[ i ] ) == role && eligible( ally.pActor ) )
          return ally.pActor;
      }
    }
    return nullptr;
  }

  void returnCompanion( Roster& state, Entity::Player& owner, size_t slot, const Common::Vector3& anchor,
                        const InstanceContentPtr& duty, uint64_t tick )
  {
    auto& companion = state.companions[ slot ];
    auto& member = *companion.pActor;
    // Allow a just-finished player cast to land through the deferred action task.
    if( !companion.returnAt || raiseInProgress( state, owner, companion.pActor, tick ) )
    {
      companion.returnAt = tick + 500;
      return;
    }
    if( tick < companion.returnAt || member.getStatus() != Common::ActorStatus::Dead ||
        member.hasCondition( Common::PlayerCondition::BetweenAreas ) )
      return;

    // Virtual players have no session to acknowledge a warp or separate field home point.
    auto destination = anchor;
    auto rotation = owner.getRot();
    if( duty )
      std::tie( destination, rotation ) = duty->getEntrancePosition();
    Common::Vector3 landing{};
    if( companion.visible && !state.pNavigation->regroup( slot, destination, landing ) &&
        !( duty && state.pNavigation->regroup( slot, anchor, landing ) ) )
      return;

    companion.returnAt = 0;
    member.removeSingleStatusEffectById( Action::Resurrection::PendingRaise );
    member.setBoundEncounterId( owner.getBoundEncounterId() );
    member.resetHp();
    member.resetMp();
    member.setStatus( Common::ActorStatus::Idle );
    if( !companion.visible )
      return; // Normal spawn will place the actor after a territory change.

    constexpr auto type = Common::WARP_TYPE_EXIT_RANGE;
    member.Chara::setPos( landing, false );
    member.setRot( rotation );
    getWorldServer().queueForPlayer( owner.getCharacterId(), ArrivalPackets{
      makeWarp( member.getId(), type, landing, rotation ),
      makeActorControl( member.getId(), Network::ActorControl::Appear, arrivalAnimation( type ), 1 ),
      makeActorControl( member.getId(), Network::ActorControl::SetStatus, static_cast< uint8_t >( member.getStatus() ) ),
      std::make_shared< HudParamPacket >( member )
    } );
  }

  void enterTerritory( Entity::Player& owner, Roster& state )
  {
    state.pNavigation.reset();
    state.navigationPending = false;
    state.territory = owner.getTerritoryId();
    state.travel = TravelMode::StayOutside;
    for( auto& companion : state.companions )
    {
      companion.detach();
      if( companion.visible && companion.pActor )
        owner.freePlayerSpawnId( companion.pActor->getId() );
      companion.visible = false;
      companion.teleportOnSpawn = false;
      companion.shield = 0;
    }

    auto& territoryMgr = Common::Service< Manager::TerritoryMgr >::ref();
    const auto type = owner.getTerritoryTypeId();
    auto pZone = territoryMgr.getTerritoryByGuId( state.territory );
    auto pInfo = territoryMgr.getTerritoryDetail( type );
    if( !pZone || !pInfo || territoryMgr.isPrivateTerritory( type ) ||
        territoryMgr.isInternalEstateTerritory( type ) || pZone->getAsQuestBattle() )
      return;

    using Use = Manager::TerritoryMgr::TerritoryIntendedUse;
    const auto use = pInfo->data().IntendedUse;
    if( use == Use::PrivateEventArea || use == Use::MSQEventArea || use == Use::FreeCompanyGarrison ||
        use == Use::BeginnerTutorial || use == Use::ChocoboTutorial )
      return;

    state.navigationPending = true;
    state.travel = TravelMode::Follow;
    if( use != Use::Town )
      return;

    // Capture arrival even when the party is called later. Districts can
    // reference their neighbouring district's main crystal.
    state.travel = TravelMode::WaitInTown;
    state.waitingPoint = owner.getPos();
    auto& cache = Common::Service< InstanceObjectCache >::ref();
    float nearest = std::numeric_limits< float >::max();
    for( const auto& [ id, pCrystal ] : getExdData().getRows< Excel::Aetheryte >() )
    {
      if( pCrystal->data().TerritoryType != type )
        continue;
      for( auto range : pCrystal->data().PopRange )
      {
        if( !range )
          continue;
        auto pArrival = cache.getPopRangeInfo( range );
        if( !pArrival || ( pArrival->m_territoryTypeId && pArrival->m_territoryTypeId != type ) )
          continue;
        if( id == static_cast< uint32_t >( pInfo->data().Aetheryte ) )
        {
          state.waitingPoint = pArrival->m_pos;
          return;
        }
        // When logging into a district without a main plaza, a local
        // aethernet shard provides a stable meeting point.
        const auto distance = Common::Util::distance( owner.getPos(), pArrival->m_pos );
        if( distance < nearest )
        {
          nearest = distance;
          state.waitingPoint = pArrival->m_pos;
        }
      }
    }
  }

  void pruneDeparted( Entity::Player& owner, Roster& state )
  {
    for( auto& companion : state.companions )
    {
      if( !companion.pActor )
        continue;
      if( state.party && companion.pActor->getPartyId() == state.party && owner.getPartyId() == state.party )
        continue;
      if( auto mgr = Common::Service< Manager::FreeCompanyMgr >::get().lock() )
        mgr->noteCompanionLogout( owner, companion.pActor->getId() );
      companion.detach();
      companion.clearEffects();
      if( companion.visible )
      {
        const auto id = companion.pActor->getId();
        if( !state.inDuty && state.territory == owner.getTerritoryId() && owner.hasSpawnedActor( id ) &&
            !owner.hasCondition( Common::PlayerCondition::BetweenAreas ) )
        {
          getWorldServer().queueForPlayer( owner.getCharacterId(), companionDeparture( id, owner.getTerritoryTypeId() ) );
          // Keep only the client's spawn slot for the warp animation. Remove
          // the actor from combat, navigation and party lookup immediately.
          companion.departureUntil = state.nextUpdate + 1000;
        }
        else
          owner.freePlayerSpawnId( id );
      }
      if( state.pNavigation )
        state.pNavigation->remove( companion.pActor->getId() - FIRST_COMPANION_ID );
      Logger::info( "Companion slot {} dismissed", companion.pActor->getId() - FIRST_COMPANION_ID + 1 );
      // Keep the action timer so dismissing and recalling cannot bypass cooldowns.
      companion.pActor.reset();
      companion.shield = 0;
      companion.visible = false;
      companion.teleportOnSpawn = false;
    }
    if( owner.getPartyId() != state.party )
      state.party = 0;
  }

  bool isCombat( int job )
  {
    using Common::ClassJob;
    return ( job >= static_cast< int >( ClassJob::Gladiator ) && job <= static_cast< int >( ClassJob::Thaumaturge ) ) ||
           ( job >= static_cast< int >( ClassJob::Paladin ) && job <= static_cast< int >( ClassJob::Astrologian ) );
  }

  OfflineRoster::Parties readParties( uint64_t characterId )
  {
    std::ifstream input( partyFolder + std::to_string( characterId ) + ".parties" );
    return OfflineRoster::Parties::read( input );
  }

  void persist( const std::string& path, const std::string& text )
  {
    auto tmp = path + ".tmp";
    std::ofstream out( tmp );
    out << text << '\n';
    out.close();
    std::error_code ec;
    if( out )
      fs::rename( tmp, path, ec );
    if( !out || ec )
      Logger::error( "Could not save companion file {}", path );
  }
}// namespace Sapphire::World::OfflinePartyDetail

void OfflineParty::prepareGear()
{
  if( !enabled )
    return;
  // The job kits can change with server rules even when the file format stays the same.
  CompanionGear::exportCatalogue( partyFolder + "equipment-33.tsv" );
}

void OfflineParty::updateGear( Entity::Player& owner, std::size_t slotIndex )
{
  auto& state = rosters.at( owner.getCharacterId() );
  auto& companion = state.companions[ slotIndex ];
  auto& member = *companion.pActor;
  refreshStats( member, companion.gear, false );
  if( companion.visible && member.getTerritoryId() == owner.getTerritoryId() )
  {
    getWorldServer().queueForPlayer( owner.getCharacterId(), std::make_shared< ModelEquipPacket >( member ) );
    getWorldServer().queueForPlayer( owner.getCharacterId(), std::make_shared< HudParamPacket >( member ) );
  }
  if( auto pParty = getPartyMgr().getParty( state.party ) )
    getPartyMgr().sendPartyUpdate( *pParty );
}

bool OfflineParty::isCompanion( uint32_t id )
{
  return enabled && id >= FIRST_COMPANION_ID && id < FIRST_COMPANION_ID + OfflineRoster::suggestions.size();
}

void OfflineParty::syncBoundEncounterId( Entity::Player& owner )
{
  if( !enabled || isCompanion( owner.getId() ) )
    return;
  auto it = rosters.find( owner.getCharacterId() );
  if( it == rosters.end() )
    return;
  auto& state = it->second;
  auto pOwner = state.pOwner.lock();
  if( !pOwner || pOwner.get() != &owner || state.travel != TravelMode::Follow ||
      !state.party || state.party != owner.getPartyId() )
    return;
  for( auto& companion : state.companions )
  {
    auto pMember = companion.pActor;
    if( !pMember || !companion.visible || pMember->getPartyId() != state.party ||
        pMember->getTerritoryId() != owner.getTerritoryId() )
      continue;
    pMember->setBoundEncounterId( owner.getBoundEncounterId() );
  }
}

void OfflineParty::rideLift( Entity::Player& owner, const Common::Vector3& destination )
{
  auto it = rosters.find( owner.getCharacterId() );
  if( it == rosters.end() || !it->second.pNavigation )
    return;
  auto& state = it->second;
  for( size_t i = 0; i < state.companions.size(); ++i )
  {
    auto& companion = state.companions[ i ];
    auto member = companion.pActor;
    if( !companion.visible || !member || !member->isAlive() || member->getTerritoryId() != owner.getTerritoryId() )
      continue;
    Common::Vector3 landing{};
    if( !state.pNavigation->regroup( i, destination, landing ) )
    {
      // The moving platform may have no static floor. Never resume the old route upstairs.
      state.pNavigation->remove( i );
      landing = destination;
    }
    companion.knockbackUntil = 0;
    member->setPos( landing, false );
  }
}

void OfflineParty::displace( Entity::Player& player, const Common::Vector3& destination, bool knockback )
{
  for( auto& [ id, state ] : rosters )
  {
    if( !state.pNavigation )
      continue;
    for( size_t slot = 0; slot < state.companions.size(); ++slot )
    {
      auto& companion = state.companions[ slot ];
      if( companion.pActor.get() != &player || !companion.visible )
        continue;
      const auto from = player.getPos();
      auto platform = Encounter::Encounter::activePlatform( player );
      const bool unsupported = player.isAlive() && platform && platform->outsidePlatform( destination );
      Common::Vector3 landing{};
      // Do not project a fall back onto the original, unbroken navmesh. If
      // placement fails, discard the old path so it can't undo the push.
      if( unsupported || !state.pNavigation->place( slot, from, destination, landing ) )
      {
        state.pNavigation->remove( slot );
        landing = destination;
      }
      if( knockback || unsupported )
        companion.cancelCast();
      // A new displacement (for example a draw-in) supersedes a prior slide.
      companion.knockbackUntil = 0;
      player.Chara::setPos( landing, false );
      if( knockback )
      {
        // The companion has no client to report its slide. Send the endpoint
        // to the owner, preserving facing, and let the move finish before AI.
        constexpr uint8_t speed = 250; // ActorMove uses tenths of a yalm per second.
        companion.knockbackUntil = Common::Util::getTimeMs() +
          static_cast< uint64_t >( Common::Util::distance( from, landing ) * 10000.f / speed );
        getWorldServer().queueForPlayer( id, std::make_shared< MoveActorPacket >(
          player, player.getRotUInt8(), Common::MoveType::Running, Common::MoveState::No, speed ) );
      }
      return;
    }
  }
}

void OfflineParty::fall( Entity::Player& player, uint64_t now, float distance )
{
  for( const auto& [ id, state ] : rosters )
  {
    for( const auto& companion : state.companions )
    {
      if( companion.pActor.get() != &player )
        continue;
      if( now < companion.knockbackUntil )
        return;
      auto pos = player.getPos();
      pos.y -= distance;
      player.Chara::setPos( pos, false );
      getWorldServer().queueForPlayer( id, std::make_shared< MoveActorPacket >(
        player, player.getRotUInt8(), Common::MoveType::Running, Common::MoveState::StartFalling, 80 ) );
      return;
    }
  }
}

Entity::PlayerPtr OfflineParty::find( uint32_t id )
{
  if( !isCompanion( id ) )
    return nullptr;
  for( const auto& entry : rosters )
  {
    for( const auto& companion : entry.second.companions )
    {
      if( companion.pActor && companion.pActor->getId() == id )
        return companion.pActor;
    }
  }

  return nullptr;
}

// Companions have no territory cell. Only extend action snapshots, leaving normal
// spawn, proximity aggro and network session lists untouched.
void OfflineParty::addActionTargets( Entity::Chara& source, std::set< Entity::GameObjectPtr >& targets,
                                     bool includeSelf, bool includeDead )
{
  if( !enabled )
    return;

  LivingWorld::addActionTargets( source, targets );
  for( const auto& [ id, state ] : rosters )
  {
    auto pOwner = state.pOwner.lock();
    if( !pOwner || !isCombatActor( state, *pOwner, source, false, true ) )
      continue;

    if( isCompanion( source.getId() ) )
    {
      targets.insert( pOwner );
      auto member = source.getAsPlayer();
      if( auto pPet = member->summon().actor( *member ); pPet && isCombatActor( state, *pOwner, *pPet ) )
        targets.insert( pPet );
      for( const auto& pMob : pOwner->m_inRangeBNpc )
      {
        if( !pMob->hasFlag( Entity::Untargetable ) &&
            ( engagedWithParty( state, *pOwner, *pMob ) || isDutyObjective( state, *pMob ) ) &&
            isCombatActor( state, *pOwner, *pMob ) && source.canInteractWithFate( *pMob ) )
          targets.insert( pMob );
      }
    }

    for( const auto& companion : state.companions )
    {
      auto pMember = companion.pActor;
      if( pMember && ( includeSelf || pMember.get() != &source ) &&
          isCombatActor( state, *pOwner, *pMember, includeDead ) )
        targets.insert( pMember );
    }
  }
}

bool OfflineParty::canResolveAction( Entity::Chara& source, Entity::Chara& target, bool includeDead )
{
  if( LivingWorld::isVisitor( source.getId() ) || LivingWorld::isVisitor( target.getId() ) )
    return LivingWorld::canResolveAction( source, target );

  if( !isCompanion( source.getId() ) && !isCompanion( target.getId() ) )
    return true;

  // A queued hit can outlive dismissal, a zone change or a new actor in the same slot.
  for( const auto& [ id, state ] : rosters )
  {
    auto pOwner = state.pOwner.lock();
    if( pOwner && isCombatActor( state, *pOwner, source, false, true ) && isCombatActor( state, *pOwner, target, includeDead ) )
      return true;
  }
  return false;
}

// These actors have no client session to receive the enlistment update.
void OfflineParty::setEnlistment( Entity::Player& member, uint16_t slot )
{
  const auto e = LivingWorld::enlistment( slot );
  member.m_gc = e.gc;
  member.m_gcRank = {};
  if( e.gc >= 1 && e.gc <= member.m_gcRank.size() )
    member.m_gcRank[ e.gc - 1 ] = e.rank;
}

Entity::PlayerPtr OfflineParty::createAdventurer( Entity::Player& owner, uint32_t id, const std::string& name, uint8_t race,
                                                  uint8_t job, uint8_t level )
{
  auto pActor = Entity::make_Player();
  pActor->setId( id );
  pActor->m_characterId = 0x7ffe000000000000ULL | id;
  setAppearance( *pActor, name, race, id % 8 );
  pActor->m_customize[ Common::CharaLook::Height ] = 20 + id * 17 % 65;
  pActor->m_customize[ Common::CharaLook::HairStyle ] = 1 + ( id / 3 ) % 4;
  pActor->m_customize[ Common::CharaLook::FaceType ] = 1 + ( id / 5 ) % 3;
  pActor->setClassJob( static_cast< Common::ClassJob >( job ) );
  pActor->setLevel( level );
  CompanionGear gear;
  refreshStats( *pActor, gear );
  pActor->m_tp = 1000;
  pActor->setConnected( true );
  pActor->setLoadingComplete( true );
  pActor->m_inRangePlayers.insert( owner.getAsPlayer() );
  return pActor;
}

std::vector< Entity::BNpcPtr > OfflineParty::nearbyEnemies( const Entity::Player& owner )
{
  return { owner.m_inRangeBNpc.begin(), owner.m_inRangeBNpc.end() };
}

void OfflineParty::setAppearance( Entity::Player& member, const std::string& name, uint8_t race, size_t variant )
{
  std::strcpy( member.m_name, name.c_str() );

  // Use the first clan and basic face, hair and tail for each 3.3 race.
  auto& look = member.m_customize;
  std::memset( look, 0, sizeof( look ) );
  look[ Common::CharaLook::Race ] = race;
  look[ Common::CharaLook::Tribe ] = 2 * race - 1;
  look[ Common::CharaLook::Gender ] = variant % 2;
  look[ Common::CharaLook::ModelType ] = 1;
  look[ Common::CharaLook::Height ] = 50;
  look[ Common::CharaLook::FaceType ] = 1;
  look[ Common::CharaLook::HairStyle ] = 1;
  look[ Common::CharaLook::SkinColor ] = ( variant + 1 ) * 9;
  look[ Common::CharaLook::HairColor ] = 12 + variant * 7;
  look[ Common::CharaLook::RaceFeatureSize ] = 50;
  look[ Common::CharaLook::RaceFeatureType ] = 1;
}

void OfflineParty::refreshStats( Entity::Player& member, CompanionGear& gear, bool restore )
{
  gear.equip( member );
  member.m_storageMap[ Common::GearSet0 ] = gear.getEquipped();
  member.m_storageMap[ Common::Bag0 ] = gear.getBag();
  std::memset( member.m_modelEquip, 0, sizeof( member.m_modelEquip ) );
  member.m_modelMainWeapon = 0;
  member.m_modelSubWeapon = 0;
  for( const auto& [ slot, pItem ] : gear.getEquipped()->getItemMap() )
    member.updateModels( static_cast< Common::GearSetSlot >( slot ), *pItem );
  member.calculateStats();
  member.calculateItemLevel();
  if( restore && member.getStatus() != Common::ActorStatus::Dead )
  {
    member.resetHp();
    member.resetMp();
  }
}

void OfflineParty::equipCrossClass( Entity::Player& member )
{
  // Only called for virtual members. setLevelForClass would persist a class
  // and publish player progression events for these sessionless actors.
  const auto level = member.getEffectiveLevel();
  member.getBorrowAction().fill( 0 );
  uint32_t slot = 0;
  for( const auto id : CompanionCombat::crossClassPriority( member.getClass() ) )
  {
    auto action = getExdData().getRow< Excel::Action >( id );
    if( !action || action->data().Level > level || action->data().UseClassJob <= 0 )
      continue;
    auto donor = getExdData().getRow< Excel::ClassJob >( action->data().UseClassJob );
    if( !donor || donor->data().WorkIndex < 0 || donor->data().WorkIndex >= member.m_classArray.size() )
      continue;
    member.m_classArray[ donor->data().WorkIndex ] = level;
    // The player validator enforces category, rewards, duplicate and slot limits.
    if( Action::AdditionalActions::update( member, 0, slot, id ) )
      ++slot;
  }
}

void OfflineParty::syncLevels( Entity::Player& owner )
{
  if( !enabled || !owner.getPartyId() )
    return;
  auto it = rosters.find( owner.getCharacterId() );
  if( it == rosters.end() || it->second.party != owner.getPartyId() )
    return;

  auto& state = it->second;
  const auto level = owner.getEffectiveLevel();
  if( !level )
    return;
  state.syncedLevel = level;
  bool changed = false;
  for( auto& companion : state.companions )
  {
    auto pMember = companion.pActor;
    if( !pMember || pMember->getPartyId() != state.party )
      continue;

    pMember->setFateId( owner.getFateId() );
    const auto previous = pMember->getLevel();
    if( previous == level )
      continue;

    if( level < previous )
    {
      companion.shield = 0;
      companion.raisePendingUntil = 0;
    }
    // Sync can change the available pet as well as its stats.
    if( auto cast = pMember->getCurrentAction(); cast && summonSpell( cast->getId() ) )
      companion.cancelCast();
    if( pMember->summon().kind() )
      pMember->summon().dismiss( *pMember );
    const auto previousSlots = pMember->getBorrowAction();
    pMember->setLevel( level );
    equipCrossClass( *pMember );
    const auto lost = [&]( uint32_t action ) {
      return std::find( previousSlots.begin(), previousSlots.end(), action ) != previousSlots.end() &&
             !Action::AdditionalActions::canUse( *pMember, action );
    };
    if( auto cast = pMember->getCurrentAction(); cast && lost( cast->getId() ) )
      companion.cancelCast();
    if( lost( 150 ) )
      pMember->removeSingleStatusEffectById( 167 );
    if( level < previous )
      CompanionCombat::syncStances( *pMember );
    // Re-equip in place so a level change keeps the party slot, hate and cooldowns.
    refreshStats( *pMember, companion.gear, false );
    if( companion.visible && pMember->getTerritoryId() == owner.getTerritoryId() )
    {
      getWorldServer().queueForPlayer( owner.getCharacterId(), std::make_shared< ModelEquipPacket >( *pMember ) );
      getWorldServer().queueForPlayer( owner.getCharacterId(), std::make_shared< HudParamPacket >( *pMember ) );
    }
    changed = true;
  }

  if( changed )
  {
    if( auto pParty = getPartyMgr().getParty( state.party ) )
      getPartyMgr().sendPartyUpdate( *pParty );
  }
}

uint32_t OfflineParty::absorb( Entity::Player& owner, uint32_t damage )
{
  if( !enabled || !owner.getPartyId() )
    return damage;
  auto it = rosters.find( owner.getCharacterId() );
  if( it == rosters.end() || it->second.party != owner.getPartyId() )
    return damage;
  for( auto& companion : it->second.companions )
  {
    if( !companion.shield || !companion.visible || !companion.pActor ||
        companion.pActor->getPartyId() != owner.getPartyId() ||
        companion.pActor->getTerritoryId() != owner.getTerritoryId() ||
        companion.shieldUntil < Common::Util::getTimeMs() )
      continue;
    auto amount = std::min( companion.shield, damage );
    companion.shield = 0;
    return damage - amount;
  }
  return damage;
}

bool OfflineParty::summon( Entity::Player& owner, std::size_t slotIndex )
{
  auto& state = rosters.at( owner.getCharacterId() );
  const auto& member = state.lineup.at( slotIndex );
  const int jobId = member.job;
  if( !isCombat( jobId ) || find( FIRST_COMPANION_ID + slotIndex ) )
    return false;
  if( owner.getPartyId() )
  {
    auto pParty = getPartyMgr().getParty( owner.getPartyId() );
    if( !pParty || state.party != owner.getPartyId() || pParty->LeaderId != owner.getId() )
      return false;
  }
  auto& companion = state.companions[ slotIndex ];
  auto path = partyFolder + std::to_string( owner.getCharacterId() ) + "-" + std::to_string( slotIndex ) + ".gear";
  if( state.guestsActive )
    companion.gear = {};
  else if( !companion.gear.load( path, owner.getCharacterId(), slotIndex ) )
  {
    Logger::error( "Cannot read companion inventory {}", path );
    Network::Util::Packet::sendChat( owner, Common::ChatType::SystemMessage, "Cannot load gear for " + member.name + "." );
    return false;
  }
  auto pMember = Entity::make_Player();
  pMember->setId( FIRST_COMPANION_ID + slotIndex );
  pMember->m_characterId = 0x7fff000000000001ULL + slotIndex;
  companion.pActor = pMember;
  configureMember( owner, slotIndex );
  getPartyMgr().onJoin( *pMember, owner );
  if( !pMember->getPartyId() )
  {
    companion.pActor.reset();
    return false;
  }
  state.party = owner.getPartyId();
  // A fast recall reuses the same entity ID. Delete the old visual before
  // spawning the replacement so its expiry cannot remove the new actor.
  companion.finishDeparture( owner, pMember->getId() );
  companion.teleportOnSpawn = !state.inDuty && state.travel != TravelMode::StayOutside;
  return true;
}

void OfflineParty::configureMember( Entity::Player& owner, std::size_t slotIndex )
{
  auto& state = rosters.at( owner.getCharacterId() );
  const auto& member = state.lineup.at( slotIndex );
  const int jobId = member.job;
  auto& companion = state.companions[ slotIndex ];
  auto pMember = companion.pActor;
  companion.detach();
  if( companion.visible )
  {
    owner.freePlayerSpawnId( pMember->getId() );
    companion.visible = false;
  }

  const auto job = static_cast< Common::ClassJob >( jobId );
  if( pMember->getClass() != job )
  {
    companion.clearEffects();
    companion.shield = 0;
    pMember->setClassJob( job );
  }
  if( state.guestsActive )
  {
    const auto slot = state.guests.identities[ slotIndex ];
    setEnlistment( *pMember, slot );
    const auto id = 0x1ffe0000u + slot - 1;
    setAppearance( *pMember, member.name, member.race, id % 8 );
    pMember->m_customize[ Common::CharaLook::Height ] = 20 + id * 17 % 65;
    pMember->m_customize[ Common::CharaLook::HairStyle ] = 1 + ( id / 3 ) % 4;
  }
  else
    setAppearance( *pMember, member.name, member.race, slotIndex );

  pMember->setLevel( owner.getEffectiveLevel() );
  equipCrossClass( *pMember );
  refreshStats( *pMember, companion.gear );
  pMember->m_tp = 1000;
  pMember->setConnected( true );
  pMember->setLoadingComplete( true );
  if( state.travel != TravelMode::StayOutside )
  {
    pMember->setTerritoryId( owner.getTerritoryId() );
    pMember->setTerritoryTypeId( owner.getTerritoryTypeId() );
  }
}

bool OfflineParty::dismissByName( Entity::Player& owner, const std::string& name )
{
  auto it = rosters.find( owner.getCharacterId() );
  if( it == rosters.end() || !owner.getPartyId() || owner.getPartyId() != it->second.party )
    return false;
  if( it->second.inDuty )
    return false;
  auto pParty = getPartyMgr().getParty( owner.getPartyId() );
  if( !pParty || pParty->LeaderId != owner.getId() )
    return false;
  for( const auto& companion : it->second.companions )
  {
    auto pMember = companion.pActor;
    if( !pMember || pMember->getPartyId() != owner.getPartyId() || pMember->getName() != name )
      continue;
    getPartyMgr().onKick( *pMember, owner );
    pruneDeparted( owner, it->second );
    return true;
  }
  return false;
}

std::vector< Entity::PlayerPtr > OfflineParty::getLootCandidates( Entity::Player& owner, uint32_t itemId )
{
  std::vector< Entity::PlayerPtr > candidates;
  auto it = rosters.find( owner.getCharacterId() );
  if( it == rosters.end() || !it->second.inDuty || it->second.guestsActive )
    return candidates;
  for( const auto& companion : it->second.companions )
  {
    auto pMember = companion.pActor;
    if( pMember && companion.visible && pMember->getPartyId() == owner.getPartyId() &&
        pMember->getTerritoryId() == owner.getTerritoryId() && companion.gear.isUpgrade( *pMember, itemId ) )
      candidates.push_back( pMember );
  }
  return candidates;
}

bool OfflineParty::grantLoot( Entity::Player& owner, uint32_t memberId, uint32_t itemId )
{
  auto it = rosters.find( owner.getCharacterId() );
  if( it == rosters.end() || !it->second.inDuty || it->second.guestsActive )
    return false;
  auto& companions = it->second.companions;
  for( size_t i = 0; i < companions.size(); ++i )
  {
    auto& companion = companions[ i ];
    auto pMember = companion.pActor;
    if( pMember && companion.visible && pMember->getId() == memberId && pMember->getPartyId() == owner.getPartyId() &&
        pMember->getTerritoryId() == owner.getTerritoryId() && companion.gear.receive( *pMember, itemId ) )
    {
      updateGear( owner, i );
      return true;
    }
  }
  return false;
}

bool OfflineParty::handleCommand( Entity::Player& owner, const std::string& message )
{
  if( !enabled || message.empty() || message.front() != '!' )
    return false;

  std::istringstream input( OfflineRoster::key( message ) );
  std::string prefix;
  std::string verb;
  std::string target;
  input >> prefix;
  if( prefix == "!conditions" && owner.getGmRank() )
  {
    std::string active;
    for( uint8_t i = 0; i < static_cast< uint8_t >( Common::PlayerCondition::Count ); ++i )
    {
      if( owner.hasCondition( static_cast< Common::PlayerCondition >( i ) ) )
        active += " " + std::to_string( i );
    }
    Logger::info( "[Conditions] {} flags [{} ] combat={} casting={} occupied={} cutscene={} duty={} events={}",
                  owner.getName(), active, owner.isInCombat(), owner.hasCondition( Common::PlayerCondition::Casting ),
                  owner.isOccupiedByEvent(), owner.isInCutscene(), owner.hasCondition( Common::PlayerCondition::BoundByDuty ),
                  owner.getEventCount() );
    return true;
  }
  if( prefix == "!fate" && OfflineRoster::key( message ) == "!fate interact" )
  {
    auto pZone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByGuId( owner.getTerritoryId() );
    if( pZone && pZone->getFateMgr() && owner.isLoadingComplete() && !owner.getEventCount() )
      pZone->getFateMgr()->interact( owner );
    return true;
  }
  if( prefix == "!boss" )
  {
    input >> verb;
    auto zone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByGuId( owner.getTerritoryId() );
    auto instance = zone ? zone->getAsInstanceContent() : nullptr;
    if( input >> target )
      verb = "help";
    const auto reply = instance && instance->getInstanceContentId() == 3
      ? instance->getDungeon().startBossTest( owner, verb )
      : "Enter Copperbell Mines and use !boss at the start of the duty.";
    Network::Util::Packet::sendChat( owner, Common::ChatType::SystemMessage, reply );
    return true;
  }
  if( prefix == "!loot" )
  {
    input >> verb;
    auto pZone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByGuId( owner.getTerritoryId() );
    auto pInstance = pZone ? pZone->getAsInstanceContent() : nullptr;
    if( pInstance && owner.isLoadingComplete() )
      Network::Util::Packet::sendChat( owner, Common::ChatType::SystemMessage, pInstance->getDungeon().vote( owner, verb ) );
    return true;
  }
  if( prefix != "!vparty" )
    return false;
  input >> verb;
  std::getline( input >> std::ws, target );
  target.erase( target.find_last_not_of( " \t\r\n" ) + 1 );

  auto reply = [ & ]( const std::string& text ) {
    Logger::info( "Companion command !vparty {} - {}", verb, text );
    Network::Util::Packet::sendChat( owner, Common::ChatType::SystemMessage, text );
  };
  auto it = rosters.find( owner.getCharacterId() );
  if( !owner.isConnected() || !owner.isLoadingComplete() || it == rosters.end() || !it->second.loaded )
  {
    reply( "Wait for the area to finish loading." );
    return true;
  }
  auto& state = it->second;
  pruneDeparted( owner, state );
  if( !state.inDuty )
    refreshLineup( owner );
  if( verb == "raise" )
  {
    if( !Action::Resurrection::accept( owner ) )
      reply( "No resurrection offer is available." );
    return true;
  }
  if( state.guestsActive )
  {
    reply( "Duty guests leave when the duty ends. Your saved party is unchanged." );
    return true;
  }
  if( verb == "match" )
  {
    if( state.inDuty || owner.getPartyId() || owner.hasCondition( Common::PlayerCondition::WaitingForDutyFinder ) )
      reply( "Leave your party and the queue before changing visitor matching." );
    else if( !target.empty() && target != "on" && target != "off" )
      reply( "Use !vparty match on or !vparty match off." );
    else
    {
      state.matchRequested = target != "off";
      reply( state.matchRequested ? "Queue solo for a regular duty to meet adventurers. Use !vparty match off to cancel." :
                                   "Visitor matching disabled." );
    }
    return true;
  }
  if( verb == "gear" || verb == "bag" || verb == "equip" )
  {
    std::istringstream options( target );
    size_t slot = 0;
    if( !( options >> slot ) || !slot || slot > state.companions.size() || !state.companions[ slot - 1 ].pActor )
    {
      reply( "Choose a called companion by slot. Use !vparty list to see your party." );
      return true;
    }
    auto& companion = state.companions[ slot - 1 ];
    auto& member = *companion.pActor;
    uint32_t page = 1;
    std::string option;
    std::string ring;
    std::string extra;
    options >> option >> ring >> extra;
    std::istringstream value( option );
    if( verb == "equip" )
    {
      uint32_t number = 0;
      if( ( option != "auto" && ( !( value >> number ) || !value.eof() || !number ) ) ||
          ( !ring.empty() && ( ring != "2" || !number ) ) || !extra.empty() )
      {
        reply( "Use !vparty equip <slot> <item number or auto>. Add 2 for the second ring." );
        return true;
      }
      if( owner.isInCombat() || member.isInCombat() || member.hasAction() )
      {
        reply( "Wait for combat and casting to finish before changing gear." );
        return true;
      }
      if( !companion.gear.select( member, number, !ring.empty() ) )
      {
        reply( "That item is unavailable for this job, level or slot." );
        return true;
      }
      updateGear( owner, slot - 1 );
      reply( number ? "Item equipped for this job." : "Automatic upgrades restored for this job." );
      return true;
    }
    if( !option.empty() && ( verb != "bag" || !( value >> page ) || !value.eof() || !ring.empty() ) )
    {
      reply( "Use !vparty gear <slot> or !vparty bag <slot> [page]." );
      return true;
    }
    for( const auto& line : companion.gear.describe( member, verb == "bag", page ) )
      reply( line );
    return true;
  }
  if( verb.empty() || verb == "list" || verb == "help" )
  {
    reply( "Use !vparty call or !vparty dismiss. Add a slot or full name for one companion." );
    reply( "Use !vparty match to find adventurers for your next regular solo queue." );
    reply( "Use !vparty switch to toggle saved parties, or !vparty switch light or !vparty switch full to choose one." );
    reply( "Save your current lineup with !vparty save light or !vparty save full." );
    reply( "Gear commands are !vparty gear <slot>, !vparty bag <slot> [page] and !vparty equip <slot> <number or auto>." );
    reply( "Use !vparty light or !vparty full to call a saved lineup and !vparty raise to accept a resurrection." );
    bool any = false;
    for( size_t i = 0; i < state.lineup.size(); ++i )
    {
      const auto& member = state.lineup[ i ];
      if( !member.job )
        continue;
      any = true;
      const auto& companion = state.companions[ i ];
      const auto& pMember = companion.pActor;
      std::string status = "Reserve";
      if( pMember )
      {
        status = ( state.travel == TravelMode::Follow && companion.visible ? "Active, Lv. " : "Waiting, Lv. " ) +
                 std::to_string( pMember->getLevel() );
      }
      reply( std::to_string( i + 1 ) + ". " + member.name + " - " + status );
    }
    if( !any )
      reply( "Create companions on the launcher's Party page first." );
    return true;
  }
  if( ( verb == "light" || verb == "full" ) && target.empty() )
  {
    target = verb;
    verb = "switch";
  }
  const bool preset = target == "light" || target == "full";
  if( verb == "call" && preset )
    verb = "switch";
  if( verb != "call" && verb != "dismiss" && verb != "save" && verb != "switch" )
  {
    reply( "Use !vparty help to see the available commands." );
    return true;
  }

  if( state.inDuty )
  {
    reply( "Your duty party is fixed until you leave the instance." );
    return true;
  }

  const bool call = verb == "call" || verb == "switch";
  if( call && owner.getPartyId() && owner.getPartyId() != state.party )
  {
    reply( "Leave your current party before calling companions." );
    return true;
  }

  if( verb == "save" || verb == "switch" )
  {
    const bool toggle = verb == "switch" && target.empty();
    if( !preset && !toggle )
    {
      reply( "Use !vparty " + verb + " light or !vparty " + verb + " full." );
      return true;
    }
    if( owner.isInCombat() || owner.isOccupiedByEvent() || owner.hasCondition( Common::PlayerCondition::BoundByDuty ) )
    {
      reply( "Wait until you are outside combat, events and duties." );
      return true;
    }
    auto parties = readParties( owner.getCharacterId() );
    unsigned current = 0;
    unsigned eligible = 0;
    for( size_t i = 0; i < state.lineup.size(); ++i )
    {
      if( state.companions[ i ].pActor )
        current |= 1u << i;
      if( state.lineup[ i ].job )
        eligible |= 1u << i;
    }
    if( toggle )
    {
      if( !parties.light || !parties.full || parties.light == parties.full )
      {
        reply( "In the launcher, open Party > Lineups and assign different groups to Light party and Full party. Then use !vparty switch." );
        return true;
      }
      if( current != parties.light && current != parties.full )
      {
        reply( "Choose a lineup with !vparty switch light or !vparty switch full." );
        return true;
      }
      target = current == parties.light ? "full" : "light";
    }

    auto& mask = target == "light" ? parties.light : parties.full;
    if( verb == "save" )
    {
      if( !current || ( target == "light" && OfflineRoster::Parties::count( current ) > 3 ) )
      {
        reply( "Call one to three companions for light or one to seven for full." );
        return true;
      }
      mask = current;
      persist( partyFolder + std::to_string( owner.getCharacterId() ) + ".parties", parties.write() );
      const auto saved = readParties( owner.getCharacterId() );
      reply( saved.write() == parties.write() ? "Saved the " + target + " party." : "Could not save your lineup." );
      return true;
    }
    if( !mask || ( mask & eligible ) != mask )
    {
      const std::string column = target == "light" ? "Light party" : "Full party";
      reply( "In the launcher, open Party > Lineups and assign companions to " + column + ". Then use !vparty " + target + "." );
      return true;
    }
    if( owner.getPartyId() )
    {
      auto pParty = getPartyMgr().getParty( owner.getPartyId() );
      if( !pParty || pParty->LeaderId != owner.getId() || pParty->PartyCount != OfflineRoster::Parties::count( current ) + 1 )
      {
        reply( "Only a companion party can switch lineups." );
        return true;
      }
    }

    auto apply = [ & ]( unsigned desired ) {
      for( size_t i = 0; i < state.lineup.size(); ++i )
        if( state.companions[ i ].pActor && !( desired & ( 1u << i ) ) &&
            !dismissByName( owner, state.companions[ i ].pActor->getName() ) )
          return false;
      for( size_t i = 0; i < state.lineup.size(); ++i )
        if( !state.companions[ i ].pActor && ( desired & ( 1u << i ) ) && !summon( owner, i ) )
          return false;
      return true;
    };
    if( apply( mask ) )
      reply( "Called the " + target + " party." );
    else
      reply( apply( current ) ? "Unable to switch. Previous lineup restored." : "Check the lineup with !vparty list." );
    return true;
  }

  const bool all = target.empty() || target == "all";
  if( !call && all && state.party )
  {
    // Disband once for a companion-only party. Never disband another player's party.
    auto pParty = getPartyMgr().getParty( state.party );
    const auto active = std::count_if( state.companions.begin(), state.companions.end(),
                                       []( const Companion& companion ) { return companion.pActor != nullptr; } );
    if( pParty && pParty->LeaderId == owner.getId() && active > 0 && active + 1 == pParty->PartyCount )
    {
      getPartyMgr().onDisband( owner );
      pruneDeparted( owner, state );
      reply( "Dismissed all companions." );
      return true;
    }
  }

  int changed = 0;
  int matched = 0;
  std::string name;
  for( size_t i = 0; i < state.lineup.size(); ++i )
  {
    const auto& member = state.lineup[ i ];
    if( !member.job )
      continue;
    auto slot = std::to_string( i + 1 );
    if( !all && target != slot && target != "0" + slot && target != OfflineRoster::key( member.name ) )
      continue;
    ++matched;
    name = member.name;
    if( call == ( state.companions[ i ].pActor != nullptr ) )
      continue;
    if( call ? summon( owner, i ) : dismissByName( owner, name ) )
      ++changed;
    else
      reply( "Could not change party membership for " + name + "." );
  }
  if( !matched )
    reply( all ? "Create companions on the launcher's Party page first."
               : "No matching companion. Use !vparty list to check names and slots." );
  else if( changed )
  {
    std::string who = all ? std::to_string( changed ) + ( changed == 1 ? " companion" : " companions" ) : name;
    reply( ( call ? "Called " : "Dismissed " ) + who + "." );
  }
  else
    reply( "No change. Use !vparty list to see the current lineup." );
  return true;
}

void OfflineParty::refreshLineup( Entity::Player& owner )
{
  auto& state = rosters.at( owner.getCharacterId() );
  const auto path = partyFolder + std::to_string( owner.getCharacterId() ) + ".party";
  std::error_code ec;
  const auto modified = fs::last_write_time( path, ec );
  if( ec )
  {
    if( ec == std::errc::no_such_file_or_directory )
      state.loaded = true;
    return;
  }
  if( state.loaded && modified == state.lineupTime )
    return;

  std::ifstream input( path );
  if( !input )
    return;
  auto lineup = OfflineRoster::read( input );
  if( input.bad() || ( state.loaded && input.fail() ) )
    return;

  std::set< std::string > usedNames{ OfflineRoster::key( owner.getName() ) };
  for( auto& member : lineup )
  {
    if( !isCombat( member.job ) || !usedNames.insert( OfflineRoster::key( member.name ) ).second )
      member = {};
  }

  const auto previous = state.lineup;
  state.lineup = lineup;
  state.lineupTime = modified;
  // The initial read establishes the saved settings for this session. Only
  // later edits can be explicit launcher requests to change membership.
  const bool initial = !state.loaded;
  state.loaded = true;
  if( initial )
    return;

  bool changed = false;
  for( size_t i = 0; i < lineup.size(); ++i )
  {
    const auto& before = previous[ i ];
    const auto& member = lineup[ i ];
    auto pMember = state.companions[ i ].pActor;
    // A chat command can override the saved active flag until the launcher changes it.
    const bool membershipChanged = before.active != member.active || !before.job;
    if( pMember && ( !member.job || ( membershipChanged && !member.active ) ) )
    {
      dismissByName( owner, pMember->getName() );
    }
    else if( !pMember && membershipChanged && member.active && ( before.job || state.party ) )
    {
      summon( owner, i );
    }
    else if( pMember && ( before.job != member.job || before.race != member.race || before.name != member.name ) )
    {
      configureMember( owner, i );
      changed = true;
    }
  }
  if( changed )
  {
    if( auto pParty = getPartyMgr().getParty( state.party ) )
      getPartyMgr().sendPartyUpdate( *pParty );
  }
}

void OfflineParty::update( Entity::Player& owner, uint64_t tickCount )
{
  if( !enabled || !owner.isConnected() || !owner.isLoadingComplete() )
    return;

  auto& state = rosters[ owner.getCharacterId() ];
  state.pOwner = owner.getAsPlayer();
  if( tickCount < state.nextUpdate )
    return;

  state.nextUpdate = tickCount + CompanionReactions::updateInterval;
  if( state.ownerLevel != owner.getEffectiveLevel() && owner.getEffectiveLevel() )
  {
    state.ownerLevel = owner.getEffectiveLevel();
    persist( partyFolder + std::to_string( owner.getCharacterId() ) + ".level", std::to_string( state.ownerLevel ) );
  }
  LivingWorld::update( owner, tickCount );
  const bool pending = !owner.isAlive() && owner.hasStatusEffect( Action::Resurrection::PendingRaise );
  if( pending && !state.raiseOffered )
    Network::Util::Packet::sendChat( owner, Common::ChatType::SystemMessage,
                                     "Resurrection offered. Use !vparty raise to accept." );
  state.raiseOffered = pending;
  // A dismissed party can have no remaining members to update.
  for( size_t i = 0; i < state.companions.size(); ++i )
  {
    auto& companion = state.companions[ i ];
    if( companion.departureUntil && ( tickCount >= companion.departureUntil || state.territory != owner.getTerritoryId() ) )
      companion.finishDeparture( owner, FIRST_COMPANION_ID + i );
  }
  if( state.territory != owner.getTerritoryId() )
    enterTerritory( owner, state );
  pruneDeparted( owner, state );
  // Reloads of the same instance clear the viewer's spawn table without
  // changing territory ID. Rebuild lost subscriptions before selecting targets.
  for( auto& companion : state.companions )
    if( companion.visible && companion.pActor && !owner.hasSpawnedActor( companion.pActor->getId() ) )
    {
      if( state.pNavigation )
        state.pNavigation->remove( companion.pActor->getId() - FIRST_COMPANION_ID );
      companion.detach();
      companion.visible = false;
    }
  if( tickCount >= state.nextRosterCheck )
  {
    state.nextRosterCheck = tickCount + 500;
    if( !state.inDuty )
    {
      const bool initial = !state.loaded;
      refreshLineup( owner );
      if( initial && state.loaded )
        Network::Util::Packet::sendChat( owner, Common::ChatType::SystemMessage, loginMessage( state.lineup ) );
    }
    if( !state.guestsActive && !owner.isInCombat() )
    {
      for( size_t i = 0; i < state.companions.size(); ++i )
      {
        auto& companion = state.companions[ i ];
        auto pActor = companion.pActor;
        if( pActor && !pActor->isInCombat() && !pActor->hasAction() &&
            companion.gear.reloadChoices( static_cast< int >( pActor->getClass() ) ) )
          updateGear( owner, i );
      }
    }
  }

  if( !state.party )
    return;

  // Direct level changes, including GM commands, can bypass player events.
  if( state.syncedLevel != owner.getEffectiveLevel() )
    syncLevels( owner );

  if( state.navigationPending )
  {
    state.navigationPending = false;
    auto pZone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByGuId( state.territory );
    if( pZone && pZone->getNaviProvider() )
      state.pNavigation = std::make_unique< CompanionNavigation >( pZone->getNaviProvider() );
    else
      Manager::PlayerMgr::sendDebug( owner,
                                     "No navigation data here. Companions will wait until the next mapped area." );
  }

  // Follow the completed summon, including when a member joins mid-ride.
  // A new actor's first spawn already includes both Mount.Id and Mode.
  constexpr uint8_t companyChocobo = 1;
  const bool riding = state.travel == TravelMode::Follow && !state.inDuty && owner.isAlive() &&
                      owner.getCurrentMount() == companyChocobo;
  for( auto& companion : state.companions )
  {
    auto& member = companion.pActor;
    if( !member )
      continue;
    const auto mount = riding && member->isAlive() ? companyChocobo : 0;
    if( member->getCurrentMount() == mount )
      continue;
    if( mount )
    {
      companion.cancelCast();
      member->setAutoattack( false );
      member->setStatus( Common::ActorStatus::Mounted );
    }
    else if( member->getStatus() == Common::ActorStatus::Mounted )
      member->setStatus( Common::ActorStatus::Idle );
    member->m_mount = mount;
    if( companion.visible )
      Network::Util::Packet::sendMount( *member );
  }

  if( !state.pNavigation )
    return;

  // An event can start between two combat decisions, including mid-cast.
  if( owner.isOccupiedByEvent() || owner.hasCondition( Common::PlayerCondition::BetweenAreas ) )
  {
    for( size_t i = 0; i < state.companions.size(); ++i )
    {
      auto& companion = state.companions[ i ];
      if( !companion.pActor )
        continue;
      state.pNavigation->stop( i );
      companion.cancelCast();
      companion.pActor->setAutoattack( false );
      companion.pActor->update( tickCount );
      if( !companion.pActor->isAlive() && companion.pActor->summon().kind() )
        companion.pActor->summon().dismiss( *companion.pActor );
    }
    return;
  }

  std::optional< InstanceContent::StartCircle > start;
  InstanceContentPtr duty;
  InstanceContentPtr darkhold;
  bool assembling = false;
  if( state.inDuty )
  {
    auto zone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByGuId( state.territory );
    duty = zone ? zone->getAsInstanceContent() : nullptr;
    if( duty )
    {
      if( duty->getInstanceContentId() == 13 )
        darkhold = duty;
      // The first visible update can arrive just after the intro ends.
      if( duty->getState() == InstanceContentState::Created ||
          std::any_of( state.companions.begin(), state.companions.end(),
                       []( const auto& slot ) { return slot.pActor && !slot.visible; } ) )
        start = duty->getStartCircle();
      assembling = start && duty->getState() == InstanceContentState::Created;
    }
  }
  const bool waiting = assembling || state.travel == TravelMode::WaitInTown;
  const auto anchor = assembling ? start->center : waiting ? state.waitingPoint : owner.getPos();
  Entity::BNpcPtr pSelected;
  Entity::BNpcPtr pAssist;
  Entity::BNpcPtr pObjective;
  const auto prefer = []( const Entity::BNpcPtr& pCandidate, const Entity::BNpcPtr& pCurrent ) {
    return !pCurrent || getHpPercent( *pCandidate ) < getHpPercent( *pCurrent ) ||
           ( getHpPercent( *pCandidate ) == getHpPercent( *pCurrent ) && pCandidate->getId() < pCurrent->getId() );
  };
  std::vector< CompanionNavigation::Obstacle > obstacles;
  TankTargets tankTargets;
  size_t engaged = 0;
  EncounterPlan plan;
  if( state.inDuty && !waiting )
    plan.collect( state, owner );

  obstacles.reserve( owner.m_inRangeBNpc.size() );
  for( const auto& pMob : owner.m_inRangeBNpc )
  {
    if( !pMob || !pMob->isAlive() || pMob->getTerritoryId() != owner.getTerritoryId() ||
        ( pMob->getBNpcType() == Common::Friendly && pMob->hasFlag( Entity::PassiveObject ) ) )
      continue;
    // A boss can expose a smaller target at its own position (Titan's heart).
    // Its inactive hitbox must not keep melee outside the exposed part.
    // A companion under Doom must be able to run through the pack to the lit tile.
    const bool onTilePath = plan.cleansingDoom && ( pMob->getBNpcBaseId() == 1753 || pMob->getBNpcBaseId() == 1754 );
    // A boss can stand directly over the nearest fruit. Allow the same
    // movement through its hitbox that a player uses to reach the cleanse.
    const bool onFruitPath = plan.cleansingVale && ( pMob->getLayoutId() == 4021158 || pMob->getLayoutId() == 3748961 ||
                                                     pMob->getLayoutId() == 4030329 || pMob->getLayoutId() == 4030332 );
    if( !onTilePath && !onFruitPath && !pMob->hasFlag( Entity::Untargetable ) && pMob->getInvincibilityType() != Common::InvincibilityIgnoreDamage )
      obstacles.push_back( { pMob->getPos(), pMob->getRadius() } );
    if( !waiting && !riding && isCombatActor( state, owner, *pMob ) && owner.canInteractWithFate( *pMob ) )
    {
      // StayAlive prevents a killing blow so a boss can retreat or change phase.
      // The party still needs to attack and hold enmity during that phase.
      const auto invincibility = pMob->getInvincibilityType();
      // Eggs have a threat list for Hatch, but breaking the whole clutch enrages Zu.
      // Let the player select an egg explicitly. Companions can kill the hatchlings.
      const bool egg = owner.getTerritoryTypeId() == 160 &&
                       ( pMob->getBNpcBaseId() == 2295 || pMob->getBNpcBaseId() == 2296 );
      const bool bestMan = owner.getTerritoryTypeId() == 373 && pMob->getBNpcBaseId() == 3048;
      const bool snow = owner.getTerritoryTypeId() == 371 &&
                        ( pMob->getBNpcBaseId() == 3340 || pMob->getBNpcBaseId() == 3341 );
      const bool attackable = !egg && !bestMan && !snow && !pMob->hasFlag( Entity::Untargetable | Entity::DeviceCharge ) &&
                              ( invincibility == Common::InvincibilityNone || invincibility == Common::InvincibilityStayAlive );
      if( attackable && engagedWithParty( state, owner, *pMob ) )
      {
        ++engaged;
        // Razor Plumes fly a scripted route and cannot be peeled off a
        // pillar with enmity. Keep the tank on Garuda while DPS intercept.
        const auto layout = pMob->getLayoutId();
        if( layout != 4246290 && layout != 4246291 &&
            !( owner.getTerritoryTypeId() == 373 && pMob->getBNpcBaseId() == 3056 ) &&
            Common::Util::distance( owner.getPos(), pMob->getPos() ) < 25.f + pMob->getRadius() )
          tankTargets.enemies.push_back( pMob );
      }
      if( state.inDuty && owner.isInCombat() && attackable &&
          Common::Util::distance( owner.getPos(), pMob->getPos() ) < 25.f + pMob->getRadius() )
      {
        if( isDutyObjective( state, *pMob ) )
        {
          if( prefer( pMob, pObjective ) )
            pObjective = pMob;
        }
        else if( engagedWithParty( state, owner, *pMob ) && prefer( pMob, pAssist ) )
          pAssist = pMob;
      }
      plan.considerCast( state, owner, *pMob, pMob->getCurrentAction() );
      for( const auto& subActor : pMob->getSubActors() )
        plan.considerCast( state, owner, *pMob, subActor.pAction );
    }
    if( !waiting && !riding && owner.isInCombat() && !pMob->hasFlag( Entity::Untargetable | Entity::DeviceCharge ) &&
        !( owner.getTerritoryTypeId() == 373 && pMob->getBNpcBaseId() == 3048 ) &&
        !( owner.getTerritoryTypeId() == 371 && ( pMob->getBNpcBaseId() == 3340 || pMob->getBNpcBaseId() == 3341 ) ) &&
        pMob->getId() == owner.getTargetId() &&
        pMob->getInvincibilityType() != Common::InvincibilityIgnoreDamage &&
        pMob->hateListHasActor( owner.getAsChara() ) &&
        Common::Util::distance( owner.getPos(), pMob->getPos() ) < 25.f + pMob->getRadius() )
      pSelected = pMob;
  }
  if( !pSelected )
    pSelected = pAssist;
  for( size_t i = 0; i < state.companions.size(); ++i )
  {
    const auto& pActor = state.companions[ i ].pActor;
    state.pNavigation->setActorId( i, pActor ? pActor->getId() : 0 );
  }
  state.pNavigation->setRegions( std::move( plan.regions ) );
  state.pNavigation->update( tickCount, std::move( obstacles ), std::move( plan.hazards ) );

  // Hate can briefly disappear between phases of a sealed boss fight.
  const bool inBattle = owner.isInCombat() ||
    std::any_of( state.companions.begin(), state.companions.end(), []( const auto& ally ) {
      return ally.visible && ally.pActor && ally.pActor->isAlive() && !ally.pActor->getActorIdToHateSlotMap().empty();
    } ) || std::any_of( plan.encounters.begin(), plan.encounters.end(), [&]( const auto& encounter ) {
      return encounter->getId() == owner.getBoundEncounterId();
    } );
  const bool hasFallen = !owner.isAlive() || std::any_of( state.companions.begin(), state.companions.end(), []( const auto& ally ) {
    return ally.visible && ally.pActor && !ally.pActor->isAlive();
  } );
  const bool canReturn = !inBattle && owner.isAlive() &&
                         ( !state.inDuty || ( duty && duty->getState() != InstanceContentState::DutyReset ) );
  CompanionReactions reactions;
  std::set< uint32_t > cleansing;
  bool refresh = false;
  for( size_t i = 0; i < state.companions.size(); ++i )
  {
    auto& companion = state.companions[ i ];
    auto pMember = companion.pActor;
    if( !pMember )
      continue;

    if( !pMember->isAlive() )
    {
      state.pNavigation->stop( i );
      companion.leaveCombat();
      if( canReturn )
        returnCompanion( state, owner, i, anchor, duty, tickCount );
      else
        companion.returnAt = 0;
      continue;
    }
    companion.returnAt = 0;
    if( tickCount < companion.knockbackUntil ||
        ( plan.onPlatform && std::any_of( plan.encounters.begin(), plan.encounters.end(),
             [&]( const auto& fight ) { return fight->outsidePlatform( pMember->getPos() ); } ) ) ||
        plan.isCaptive( *pMember ) || pMember->hasStatusEffectByFlag( Common::StatusEffectFlag::LockControl ) ||
        ( pMember->hasStatusEffectByFlag( Common::StatusEffectFlag::LockMovement ) &&
          pMember->hasStatusEffectByFlag( Common::StatusEffectFlag::LockActions ) ) )
    {
      state.pNavigation->stop( i );
      companion.cancelCast();
      // This branch skips the normal actor update. Timed control effects
      // such as Stone Skull must still expire while the companion is stunned.
      pMember->updateStatusEffects();
      continue;
    }
    // Normal combat positioning can take a member up to 29 yalms from the owner.
    constexpr float regroupDistance = 30.f;
    // A far corner of Amandine's room can be over 40 yalms from the tank.
    // Let the assigned runner reach it without warping back mid-interaction.
    const bool runningLamp = plan.lampRoom && plan.pDevice && !pObjective &&
                             OfflineRoster::effectiveRole( state.lineup[ i ] ) == OfflineRoster::Damage;
    // A closing entrance can strand a follower well inside the usual 30y
    // catch-up distance. Only recover at bind, on the far side of the wall.
    const auto separatedAtSeal = [&] {
      const auto bound = owner.getBoundEncounterId();
      if( !bound || pMember->getBoundEncounterId() == bound )
        return false;
      for( const auto& fight : plan.encounters )
      {
        if( fight->getId() != bound || !fight->isLocked() )
          continue;
        const auto& pos = pMember->getPos();
        const auto radius = fight->getSafeRadius();
        const bool atEdge = radius > 0.f ? Common::Util::distance( pos, fight->getArenaCenter() ) > radius :
                                          !fight->isPositionInside( pos );
        return atEdge && !state.pNavigation->hasLineOfSight( pos, anchor ) &&
               !state.pNavigation->hasClearPath( pos, anchor );
      }
      return false;
    };
    // Old r1r1 meshes have a break at each stone door, even when open.
    // Use the shared group plane, offset from the event object on the stairs.
    const auto separatedAtDoor = [&] {
      if( !darkhold )
        return false;
      const auto across = [&]( const char* name, Common::Vector3 center, bool alongX = false ) {
        const auto leader = anchor - center;
        const auto member = pMember->getPos() - center;
        const float side = alongX ? leader.x : leader.z;
        if( std::abs( side ) < 3.f || std::abs( side ) > 12.f || std::abs( leader.y ) > 3.f ||
            std::abs( alongX ? leader.z : leader.x ) > 6.f || std::abs( member.y ) > 6.f ||
            std::abs( alongX ? member.z : member.x ) > 16.f ||
            std::abs( alongX ? member.x : member.z ) > 20.f || side * ( alongX ? member.x : member.z ) >= 0.f )
          return false;
        auto door = darkhold->getEObjByName( name );
        return door && door->getState() == eDoorState::Open && !door->isCollisionEnabled() &&
               !state.pNavigation->hasClearPath( pMember->getPos(), anchor );
      };
      return across( "CellGate", { 80.f, 1.f, 160.f } ) || across( "GulletGate", { 144.f, -7.f, 160.f } ) ||
             across( "Grandhallgate", { 96.f, -7.f, 112.f }, true ) || across( "TaulurdGate", { -111.f, -23.f, 0.f } );
    };
    if( !runningLamp && !plan.onPlatform && state.travel == TravelMode::Follow && companion.visible && owner.isAlive() &&
        ( Common::Util::distance( pMember->getPos(), anchor ) > regroupDistance || separatedAtSeal() ||
          separatedAtDoor() ) )
    {
      Common::Vector3 landing{};
      if( state.pNavigation->regroup( i, anchor, landing ) )
      {
        companion.cancelCast();
        getWorldServer().queueForPlayer( owner.getCharacterId(), teleportRegroup( *pMember, landing ) );
      }
    }
    // Lockout can bind the owner and boss before the virtual party is updated.
    // Preserve enmity against enemies entering the same encounter.
    pMember->setBoundEncounterId( owner.getBoundEncounterId() );
    if( !pMember->getActorIdToHateSlotMap().empty() )
    {
      // One enemy can reset while the leader is still fighting the rest of the pack.
      for( const auto& pHated : pMember->getHateList() )
      {
        if( pHated && pHated->isBattleNpc() && ( !owner.isAlive() || !isCombatActor( state, owner, *pHated ) ) )
          pHated->getAsBNpc()->deaggro( pMember );
      }
    }

    const auto job = pMember->getClass();
    const auto& member = state.lineup[ i ];
    const auto attackReach = std::min( 25.f, OfflineRoster::attackReach( member.job ) );
    // Virtual players share their owner's combat state while following. Support
    // gambits can run without an enemy target, including between pulls.
    const bool fighting = !waiting && !riding && owner.isAlive() && owner.isInCombat() && pMember->isAlive();
    // A fallen leader can still be rescued during an active pull.
    const bool combatCondition = !waiting && !riding && inBattle;
    if( combatCondition && !pMember->isInCombat() )
      pMember->setCondition( Common::PlayerCondition::InCombat );
    else if( !combatCondition && pMember->isInCombat() )
      pMember->removeCondition( Common::PlayerCondition::InCombat );
    const bool tank = fighting && OfflineRoster::effectiveRole( member ) == OfflineRoster::Tank;
    auto assigned = tank ? tankTargets.choose( state, plan, companion, pSelected ) : nullptr;
    const auto pEnemy = assigned ? assigned : pObjective ? pObjective : pSelected;
    const bool recovering = assigned && assigned->hateListGetHighest() != pMember;
    const bool assisting = tank && !assigned && pEnemy &&
                           ( tankTargets.assigned.count( pEnemy->getId() ) ||
                             activeTank( state, plan, pEnemy->hateListGetHighest() ) );
    // Give the pull one GCD to settle before committing the off-tank's
    // weaponskills. An incoming add may need an immediate Lob after Provoke.
    if( !assisting )
      companion.assistSince = 0;
    else if( !companion.assistSince || companion.pAttackTarget.lock() != pEnemy )
      companion.assistSince = tickCount;
    const bool hasEnemy = fighting && pEnemy && pEnemy->isAlive();
    if( !hasEnemy )
      companion.pAttackTarget.reset();
    else if( companion.pAttackTarget.lock() != pEnemy )
    {
      companion.pAttackTarget = pEnemy;
      // Give tanks the first opportunity to establish enmity. Support actions
      // and hazard avoidance are independent of the offensive reaction timer.
      companion.attackAt = OfflineRoster::effectiveRole( member ) == OfflineRoster::Tank ?
                             tickCount : reactions.next( tickCount );
      companion.nextAttackCheck = 0;
    }
    pMember->setFateId( owner.getFateId() );
    const auto hp = pMember->getHp();
    const auto mp = pMember->getMp();
    const auto tp = pMember->getTp();
    const bool evading = companion.visible && state.pNavigation->planEscape( i, pMember->getPos() );
    auto pCast = pMember->getCurrentAction();
    if( pCast )
    {
      // Keep the original target through the cast, even if the leader changes selection.
      auto pTarget = companion.pCastTarget.lock();
      bool valid = !evading && pTarget != nullptr && !( companion.buffStatus && fighting );
      if( valid && Action::Resurrection::isSpell( pCast->getId() ) )
      {
        valid = pMember->canResolveAction( *pTarget, true ) && Action::Resurrection::canTarget( *pMember, *pTarget ) &&
                state.pNavigation->hasLineOfSight( pMember->getPos(), pTarget->getPos(), pTarget->getId() );
      }
      else if( valid )
      {
        valid = owner.isAlive() && ( !companion.combatCast || fighting ) &&
                pMember->canResolveAction( *pTarget ) &&
                inActionRange( *pMember, *pTarget, pTarget->isPlayer() ? 25.f : attackReach, *state.pNavigation );
      }
      if( !valid )
        companion.cancelCast();
    }

    pMember->update( tickCount );
    // Virtual players never pass through PlayerMgr's session tick. Keep pets
    // independent of their master's cast bar and global cooldown.
    auto& summon = pMember->summon();
    if( summon.kind() )
    {
      if( waiting || !companion.visible || ( summon.turret() && !fighting ) )
        summon.dismiss( *pMember );
      else
        summon.update( *pMember, tickCount );
    }
    if( companion.visible && ( pMember->getHp() != hp || pMember->getMp() != mp || pMember->getTp() != tp ) )
      getWorldServer().queueForPlayer( owner.getCharacterId(), std::make_shared< HudParamPacket >( *pMember ) );
    if( pMember->hasAction() )
      continue;
    if( pCast )
    {
      if( !pCast->isInterrupted() )
      {
        // A summon has no status ID. Reserve its deferred result too, or
        // the next decision can start a second cast before the actor exists.
        if( companion.buffStatus || summonSpell( pCast->getId() ) )
          companion.buffPendingUntil = tickCount + 500;
        if( dynamic_cast< GuardAction* >( pCast.get() ) )
        {
          companion.shield = pMember->getStatValue( Common::BaseParam::Vitality ) / 2 + pMember->getLevel();
          companion.shieldUntil = tickCount + 5000;
          companion.nextGuard = tickCount + 10000;
        }
        // Wait for the normal action integrity task before making another decision.
        companion.nextAction = tickCount + 300;
        if( Action::Resurrection::isSpell( pCast->getId() ) )
        {
          companion.raisePendingUntil = tickCount + 500;
          companion.nextAction = companion.raisePendingUntil;
        }
      }
    }
    const auto heal = riding ? HealingTarget{} : selectHealTarget( state, owner, i, tickCount );
    const auto pEnemyCast = hasEnemy ? pEnemy->getCurrentAction() : nullptr;
    const OfflineRoster::CombatState combat{
      pMember->getMaxMp() ? static_cast< int >( pMember->getMp() * 100 / pMember->getMaxMp() ) : 100,
      pEnemyCast && !pEnemyCast->isInterrupted() && pEnemyCast->getCastTimeRest() > 0, engaged,
      pMember->hasStatusEffectByFlag( Common::StatusEffectFlag::CanDispel ), hasEnemy && pEnemy == pObjective
    };
    auto action = riding ? OfflineRoster::Wait :
      OfflineRoster::decide( member, getHpPercent( owner ), hasEnemy ? getHpPercent( *pEnemy ) : 100,
                             tickCount >= companion.nextGuard, pMember->isInCombat(), hasEnemy, heal.hp, combat );
    if( action == OfflineRoster::Heal || action == OfflineRoster::HealParty )
    {
      const auto pSpell = getExdData().getRow< Excel::Action >( getHealAction( job ) );
      if( !pSpell || pSpell->data().Level > pMember->getEffectiveLevel() ||
          !Action::AdditionalActions::canUse( *pMember, getHealAction( job ) ) )
        action = hasEnemy ? OfflineRoster::Attack : OfflineRoster::Wait;
    }
    auto pFallen = hasFallen && !riding && !evading && heal.hp >= 35 ?
                     selectRaiseTarget( state, owner, i, tickCount ) : nullptr;
    // Release a Swiftcast reservation on the first decision after animation
    // lock, even if the KO moved out of range or triage took priority.
    if( tickCount >= companion.nextAction )
      companion.raisePendingUntil = 0;
    // Keep MP for healing through long boss fights and consecutive pulls.
    const bool karlabos = pEnemy && pEnemy->getTerritoryTypeId() == 387 && pEnemy->getBNpcBaseId() == 3258;
    const bool healingReserve = state.inDuty && combat.mpPercent < ( karlabos ? 85 : 35 ) &&
        OfflineRoster::effectiveRole( member ) == OfflineRoster::Healer &&
        ( action == OfflineRoster::Attack || action == OfflineRoster::AutoAttackPartyTarget );
    if( healingReserve )
      action = OfflineRoster::Wait;
    const auto cleanse = CompanionCombat::cleanseAction( job );
    Entity::PlayerPtr pCleanse;
    // In Sastasha Hard a single remaining Slime tick can kill the
    // recipient of Tail Screw. Keep Esuna available while conserving MP.
    if( cleanse && !pFallen && !waiting && !evading && fighting && heal.hp >= ( karlabos ? 40 : 65 ) &&
        tickCount >= companion.nextAction && ( action != OfflineRoster::Wait || ( karlabos && healingReserve ) ) &&
        OfflineRoster::effectiveRole( member ) == OfflineRoster::Healer &&
        CompanionCombat::ready( *pMember, cleanse, companion.recasts, tickCount ) )
    {
      auto consider = [ & ]( const Entity::PlayerPtr& pTarget ) {
        if( !pCleanse && pTarget && pTarget->isAlive() && !cleansing.count( pTarget->getId() ) &&
            pTarget->hasStatusEffectByFlag( Common::StatusEffectFlag::CanDispel ) &&
            inActionRange( *pMember, *pTarget, 25.f, *state.pNavigation ) )
          pCleanse = pTarget;
      };
      if( karlabos )
        if( auto cast = pEnemy->getCurrentAction(); cast && cast->getId() == 3060 )
        {
          auto victim = cast->getTargetChara();
          if( victim && victim->hasStatusEffect( 569 ) )
            consider( victim->getAsPlayer() );
        }
      consider( owner.getAsPlayer() );
      for( const auto& ally : state.companions )
        if( ally.visible )
          consider( ally.pActor );
      if( pCleanse )
      {
        cleansing.insert( pCleanse->getId() );
        action = OfflineRoster::HealParty;
      }
    }
    // Let the other tank establish a lead before assisting with ordinary swings.
    if( assisting && ( action == OfflineRoster::AutoAttackPartyTarget || action == OfflineRoster::Attack ) &&
        ( tankTargets.assigned.count( pEnemy->getId() ) || pEnemy->hateListGetHighestValue() <=
          2ULL * pEnemy->hateListGetValue( pMember ) + pMember->getEffectiveLevel() * 2 ) )
      action = OfflineRoster::Wait;
    PartyBuff buff;
    const bool preparing = !fighting && action == OfflineRoster::Wait && combat.mpPercent >= 50;
    const bool assistingAttack = hasEnemy && ( action == OfflineRoster::AutoAttackPartyTarget || action == OfflineRoster::Attack );
    // Pair Nocturnal with a regen healer. With a Scholar, leave shielding to
    // Galvanize. Two Astrologians use party order to agree on opposite sects.
    const auto wantsBarrier = [&] {
      if( job != Common::ClassJob::Astrologian ) return false;
      bool regen = owner.getClass() == Common::ClassJob::Whitemage ||
                   owner.getClass() == Common::ClassJob::Conjurer || owner.hasStatusEffect( 839 );
      if( owner.getClass() == Common::ClassJob::Scholar || owner.hasStatusEffect( 840 ) ) return false;
      for( size_t slot = 0; slot < state.companions.size(); ++slot )
      {
        const auto& other = state.companions[ slot ];
        if( slot == i || !other.pActor || !other.visible ) continue;
        const auto ally = other.pActor->getClass();
        if( ally == Common::ClassJob::Scholar ) return false;
        if( ally == Common::ClassJob::Whitemage || ally == Common::ClassJob::Conjurer ||
            ( ally == Common::ClassJob::Astrologian && slot < i ) ) regen = true;
      }
      return regen;
    };
    const bool defending = OfflineRoster::effectiveRole( member ) == OfflineRoster::Tank &&
                           ( fighting ? !assisting : owner.getRole() != Common::Role::Tank );
    // Establish the job stance before committing to a borrowed party buff.
    if( preparing && !pFallen && !waiting && !evading && !riding && companion.visible &&
        state.travel == TravelMode::Follow && owner.isAlive() && pMember->isAlive() &&
        tickCount >= companion.nextAction && tickCount >= companion.buffPendingUntil )
    {
      const auto skill = CompanionCombat::stance( *pMember, companion.recasts, tickCount, defending, wantsBarrier(), false );
      if( skill ) buff = { skill, 0, pMember };
    }
    if( !buff.action && ( preparing || assistingAttack ) && !pFallen && !evading && !riding && !runningLamp &&
        state.travel == TravelMode::Follow && companion.visible && owner.isAlive() && pMember->isAlive() &&
        tickCount >= companion.nextAction )
      buff = selectPartyBuff( state, owner, i, tickCount, fighting );
    if( !buff.action && !pFallen && !evading && !runningLamp && fighting && companion.visible &&
        tickCount >= companion.nextAction && OfflineRoster::effectiveRole( member ) == OfflineRoster::Healer &&
        ( assistingAttack || ( healingReserve && action == OfflineRoster::Wait ) ) )
    {
      const auto skill = CompanionCombat::recoverMana( *pMember, companion.recasts, tickCount );
      if( skill ) buff = { skill, 0, pMember };
    }
    const bool shootingStance = pMember->hasStatusEffect( 865 ) || pMember->hasStatusEffect( 858 );
    const bool automatic = !buff.action && !pFallen && !shootingStance && action == OfflineRoster::AutoAttackPartyTarget;
    const bool attacking = !buff.action && !pFallen && assistingAttack;
    if( attacking && recovering && !evading )
      tankTargets.assigned.insert( pEnemy->getId() );
    const bool reacting = attacking && tickCount < companion.attackAt;
    pMember->setAutoattack( automatic && !evading && !reacting );
    const bool healing = action == OfflineRoster::HealParty || action == OfflineRoster::Heal;
    const bool support = buff.action || pFallen || healing || action == OfflineRoster::Guard;
    auto pAlly = buff.action ? buff.target : pFallen ? pFallen : pCleanse ? pCleanse :
                 action == OfflineRoster::HealParty ? heal.pAlly : owner.getAsPlayer();
    const bool approachAlly = support && companion.visible && pAlly != pMember &&
                              !inActionRange( *pMember, *pAlly, 25.f, *state.pNavigation );
    const bool rescue = plan.pDevice && owner.getTerritoryTypeId() == 360 &&
                        plan.pDevice->getName().find( "Thalsscepter" ) == 0;
    const bool operate = plan.pDevice && ( !plan.lampRoom || runningLamp ) && fighting && !evading && !support && companion.visible &&
                         !pMember->hasAction() && ( !hasEnemy || assistingAttack ) &&
                         ( rescue || OfflineRoster::effectiveRole( member ) == OfflineRoster::Damage );
    const bool trackEnemy = hasEnemy && !approachAlly && !operate;
    const bool tanking = trackEnemy && OfflineRoster::effectiveRole( member ) == OfflineRoster::Tank &&
                         pEnemy->hateListGetHighest() == pMember && !pEnemy->hasAction();
    auto focus = operate ? plan.pDevice->getPos() : approachAlly ? pAlly->getPos() : trackEnemy ? pEnemy->getPos() : anchor;
    auto range = approachAlly ? 16.f : trackEnemy ? std::min( OfflineRoster::targetDistance( member ), attackReach - 0.5f ) : 0.f;
    // At mid range an eight-yalm cone can never reach its primary target.
    // Leave explicit maximum spacing and encounter objectives alone.
    if( trackEnemy && attacking && !pObjective && !evading && engaged >= 3 && member.targetRange == OfflineRoster::Mid &&
        pMember->getEffectiveLevel() >= 18 &&
        ( ( ( job == Common::ClassJob::Archer || job == Common::ClassJob::Bard ) && pMember->getEffectiveLevel() < 50 ) ||
          ( job == Common::ClassJob::Machinist && pMember->getEffectiveLevel() < 46 ) ) )
      range = 6.f;
    auto facing = Action::Facing::Any;
    if( attacking && !operate && !evading && !OfflineRoster::isRanged( member.job ) && !pObjective &&
        OfflineRoster::effectiveRole( member ) == OfflineRoster::Damage && pEnemy->hateListGetHighest() != pMember )
      facing = CompanionCombat::preferredFacing( *pMember, *pEnemy, companion.recasts, tickCount );
    Common::Vector3 dest{};
    auto movementAnchor = operate && ( runningLamp || owner.getTerritoryTypeId() == 363 || owner.getTerritoryTypeId() == 361 ) ? focus : anchor;
    // Keep Garuda outside the ring of stones, facing away from the party.
    // Leave telegraph dodges and the reduced storm arena to normal navigation.
    if( tanking && !evading && pEnemy->getLayoutId() == 4246177 && !pEnemy->hasFlag( Entity::TurningDisabled ) )
    {
      for( const auto& fight : plan.encounters )
      {
        if( !fight || fight->getBNpc( 4246177 ) != pEnemy )
          continue;
        for( uint32_t layout = 4246138; layout <= 4246141; ++layout )
        {
          if( auto rock = fight->getBNpc( layout ); rock && rock->isAlive() )
          {
            movementAnchor = fight->getArenaCenter();
            const float z = focus.z - movementAnchor.z;
            if( std::abs( z ) < 14.f )
              focus = { movementAnchor.x, focus.y, movementAnchor.z + ( z > 0.f ? 14.f : -14.f ) };
            break;
          }
        }
        break;
      }
    }
    if( assembling || ( start && !companion.visible && start->contains( owner.getPos() ) ) )
    {
      if( companion.visible && start->contains( pMember->getPos() ) )
        continue;
      dest = state.pNavigation->placeAtStart( i, start->center, start->radius );
    }
    else if( !state.pNavigation->step( i, tickCount, movementAnchor, focus, operate ? 1.5f : range, dest, member.distance,
                                  trackEnemy ? pEnemy->getRadius() : 0.f, tanking, facing,
                                  trackEnemy ? pEnemy->getRot() : 0.f, riding, trackEnemy ? pEnemy->getId() : 0 ) )
    {
      if( companion.visible )
      {
        companion.detach();
        owner.freePlayerSpawnId( pMember->getId() );
        companion.visible = false;
      }
      continue;
    }

    const bool spawning = !companion.visible;
    if( spawning )
    {
      pMember->setTerritoryId( owner.getTerritoryId() );
      pMember->setTerritoryTypeId( owner.getTerritoryTypeId() );
      pMember->Chara::setPos( dest, false );
      pMember->setRot( owner.getRot() );
      auto pSpawn = std::make_shared< PlayerSpawnPacket >( *pMember, owner );
      if( !owner.isActorSpawnIdValid( pSpawn->data().Index ) )
        continue;
      if( state.guestsActive )
        LivingWorld::setCompanyTag( pSpawn->data().FreeCompanyTag, state.guests.identities[ i ] );
      else if( auto fc = Common::Service< Manager::FreeCompanyMgr >::ref().companionCompany( owner, pMember->getId() ) )
        fc->getTag().copy( reinterpret_cast< char* >( pSpawn->data().FreeCompanyTag ), 5 );
      if( companion.teleportOnSpawn )
      {
        getWorldServer().queueForPlayer( owner.getCharacterId(), teleportSpawn( pSpawn ) );
        companion.teleportOnSpawn = false;
      }
      else
        getWorldServer().queueForPlayer( owner.getCharacterId(), pSpawn );
      Logger::info( "Companion slot {} spawn queued in territory {}", i + 1, state.territory );
      // Keep the owner subscribed to deferred hits, status changes and death packets.
      pMember->m_inRangePlayers.insert( owner.getAsPlayer() );
      companion.visible = true;
      refresh = true;
    }
    else if( Common::Util::distance( pMember->getPos(), dest ) > 0.08f ||
             std::abs( pMember->getPos().y - dest.y ) > 0.03f )
    {
      auto pMove = moveCompanion( *pMember, dest, state.pNavigation->getSpeed( i ) );
      if( state.pNavigation->isFalling( i ) )
        pMove->data().animationState = Common::MoveState::StartFalling;
      getWorldServer().queueForPlayer( owner.getCharacterId(), pMove );
    }

    const auto stance = fighting ? Common::Stance::Active : Common::Stance::Passive;
    if( pMember->getStance() != stance || ( spawning && fighting ) )
    {
      pMember->setStance( stance );
      Network::Util::Packet::sendActorControl( owner, pMember->getId(), Network::ActorControl::ToggleWeapon, stance, 1 );
      Network::Util::Packet::sendActorControl( owner, pMember->getId(), Network::ActorControl::SetBattle, fighting );
    }
    const auto targetId = attacking ? pEnemy->getId() : support ? pAlly->getId()
                                                                : Common::INVALID_GAME_OBJECT_ID64;
    if( targetId != pMember->getTargetId() || ( spawning && attacking ) )
    {
      pMember->setTargetId( targetId );
      Network::Util::Packet::sendActorControlTarget( owner, pMember->getId(), Network::ActorControl::SetTarget,
                                                     0, 0, 0, 0, targetId );
    }

    if( operate )
    {
      pMember->setAutoattack( false );
      if( Common::Util::distance( pMember->getPos(), focus ) <= 3.f &&
          state.pNavigation->hasLineOfSight( pMember->getPos(), focus ) )
      {
        if( plan.lampRoom )
          plan.lampRoom->extinguishLamp( *pMember, *plan.pDevice );
        else
          plan.pDeviceEncounter->activateDevice( plan.pDevice->getName(), pMember.get() );
      }
      plan.pDevice.reset();
      continue;
    }

    if( waiting || evading || reacting || !pMember->isAlive() ||
        ( !buff.action && !pFallen && ( !owner.isAlive() || action == OfflineRoster::Wait ) ) )
      continue;
    auto pTarget = attacking ? pEnemy->getAsChara() : pAlly->getAsChara();
    const auto reach = attacking ? attackReach : 25.f;
    const bool inReach = pTarget == pMember || inActionRange( *pMember, *pTarget, reach, *state.pNavigation );
    const auto pull = attacking && recovering ? tankPull( companion, *pEnemy, *state.pNavigation, tickCount, inReach ) : 0;
    if( !pFallen && !inReach && !pull )
      continue;
    auto pWeapon = pMember->getEquippedWeapon();
    if( !pWeapon )
      continue;

    if( pTarget != pMember )
    {
      const auto delta = pTarget->getPos() - pMember->getPos();
      pMember->setRot( std::atan2( delta.x, delta.z ) );
    }
    auto& actionMgr = Common::Service< Manager::ActionMgr >::ref();
    if( automatic && inReach && !OfflineRoster::isCaster( member.job ) && !pMember->hasStatusEffect( 496 ) &&
        tickCount >= companion.nextSwing )
    {
      pMember->autoAttack( pTarget );
      companion.nextSwing = tickCount + pWeapon->getDelay();
    }
    if( ( attacking && assisting && tickCount < companion.assistSince + 2500 ) ||
        tickCount < companion.nextAction ||
        ( attacking && !pull && tickCount < companion.nextAttackCheck ) )
      continue;

    uint64_t actionTarget = targetId;
    uint16_t actionId = buff.action ? buff.action : stoneskin;
    if( pFallen )
    {
      actionId = Action::Resurrection::getSpell( *pMember );
      if( combatCondition && !pMember->hasStatusEffect( 167 ) &&
          CompanionCombat::borrowedReady( *pMember, 150, companion.recasts, tickCount ) )
      {
        actionId = 150; // Swiftcast
        actionTarget = pMember->getId();
      }
    }
    else if( attacking )
    {
      actionId = pull ? pull : assisting ? 0 :
        CompanionCombat::interruptAction( *pMember, *pEnemy, companion.recasts, tickCount );
      if( !actionId && !recovering && pEnemy->getHp() * 5ull < pEnemy->getMaxHp() &&
          CompanionCombat::borrowedReady( *pMember, 36, companion.recasts, tickCount ) )
        actionId = 36; // Mercy Stroke
      if( !actionId && !recovering && pEnemyCast && !pEnemyCast->isInterrupted() &&
          !pEnemy->hasStatusEffect( 182 ) && !pEnemy->hasStatusEffect( 183 ) &&
          CompanionCombat::borrowedReady( *pMember, 169, companion.recasts, tickCount ) )
        actionId = 169; // Virus before a hostile cast lands
      if( !actionId && !recovering )
      {
        actionId = CompanionCombat::stance( *pMember, companion.recasts, tickCount, defending, wantsBarrier(), true );
        if( !actionId )
          actionId = CompanionCombat::supportAction( *pMember, *pEnemy, companion.recasts, tickCount, defending );
        if( actionId ) actionTarget = pMember->getId();
      }
      if( !actionId && job == Common::ClassJob::Ninja )
      {
        actionId = CompanionCombat::ninjutsu( *pMember, companion.recasts, tickCount );
        if( Action::Ninja::sign( actionId ) || actionId == 2269 ) actionTarget = pMember->getId();
      }
      if( !actionId )
        actionId = selectPetAction( companion, pEnemy, engaged, tickCount, actionTarget );
      if( !actionId && !assisting && engaged >= 3 && ( tank || pMember->getRole() != Common::Role::Tank ) )
      {
        // Avoid stealing another tank's pack with a high-enmity area skill.
        if( !tank || std::all_of( tankTargets.enemies.begin(), tankTargets.enemies.end(),
                                  [&]( const auto& target ) { return target->hateListGetHighest() == pMember; } ) )
          actionId = CompanionCombat::selectAreaAttack( *pMember, *pEnemy, companion.recasts, tickCount, actionTarget );
      }
      if( !actionId )
        actionId = pMember->getRole() == Common::Role::Tank
          ? CompanionCombat::tankAttack( *pMember, *pEnemy, companion.recasts, tickCount, assisting || !tank )
          : CompanionCombat::selectAttack( *pMember, *pEnemy, companion.recasts, tickCount );
      if( actionId == 166 || actionId == 3581 || actionId == 149 )
        actionTarget = pMember->getId();
    }
    else if( pCleanse )
      actionId = cleanse;
    else if( healing )
    {
      actionId = action == OfflineRoster::HealParty && heal.areaHeal ? heal.areaHeal :
        CompanionCombat::singleHeal( *pMember, *pAlly, getHpPercent( *pAlly ), fighting,
                                     companion.recasts, tickCount, getHealAction( job ) );
    }
    if( !actionId )
    {
      // Vary the next rotation check by one update while waiting for a usable
      // skill. Weapon swings and the actual recast deadlines stay independent.
      if( attacking )
      {
        auto& rng = Common::Service< Common::Random::RNGMgr >::ref();
        const auto updates = rng.getRandGenerator< int >( 1, 2 ).next();
        companion.nextAttackCheck = tickCount + updates * CompanionReactions::updateInterval;
      }
      continue;
    }
    auto pData = getExdData().getRow< Excel::Action >( actionId );
    if( !pData || tickCount < companion.recasts[ pData->data().RecastGroup ] ||
        ( healing && !pFallen && !CompanionCombat::ready( *pMember, actionId, companion.recasts, tickCount ) ) )
      continue;
    const auto& data = pData->data();
    if( !pFallen && action == OfflineRoster::Guard )
    {
      auto pGuard = std::make_shared< GuardAction >( pMember, owner.getAsPlayer() );
      if( pGuard->init() && pGuard->preCheck() )
      {
        pMember->setCurrentAction( pGuard );
        pGuard->start();
      }
      else
        companion.nextGuard = tickCount + 3000;
    }
    else if( actionId == 2864 || actionId == 2865 )
    {
      const auto previous = summon.actorId();
      actionMgr.handlePlacedAction( *pMember, actionId, actionId == 2865 ? pEnemy->getPos() : pMember->getPos(), 0 );
      if( !summon.turret() || previous == summon.actorId() )
      {
        // A rejected placement must not starve the normal weapon rotation.
        companion.recasts[ data.RecastGroup ] = tickCount + 1000;
        continue;
      }
    }
    else if( !actionMgr.handleTargetedAction( *pMember, actionId, actionTarget, 0 ) )
    {
      // A stale proc or unavailable stance must not starve the whole rotation.
      // Leave the shared weaponskill/spell recast free on a rejected request.
      if( ( attacking || actionId == 150 ) && data.RecastGroup != 58 )
        companion.recasts[ data.RecastGroup ] = tickCount + 1000;
      continue;
    }
    companion.buffStatus = buff.status;
    companion.buffPendingUntil = buff.action ? tickCount + 500 : 0;
    if( pMember->hasAction() )
    {
      companion.combatCast = fighting;
      companion.pCastTarget = actionTarget == pMember->getId() ? pMember->getAsChara() : pTarget;
      state.pNavigation->stop( i );
    }
    else
    {
      companion.nextAction = tickCount + 600;
      if( pFallen )
      {
        // Both Swiftcast preparation and an instant raise need a reservation
        // because neither leaves a current action for other casters to see.
        companion.pCastTarget = pFallen;
        companion.raisePendingUntil = tickCount + ( actionId == 150 ? 1200 : 500 );
      }
      else if( data.CastTime )
        continue;
    }
    const auto category = static_cast< Common::ActionCategory >( data.Category );
    companion.recasts[ data.RecastGroup ] = tickCount + Math::CalcStats::actionTimeMs( *pMember, category, data.RecastTime * 100 );
  }

  if( refresh )
  {
    if( auto pParty = getPartyMgr().getParty( state.party ) )
      getPartyMgr().sendPartyUpdate( *pParty );
  }
}

namespace
{
  void releaseGuests( Entity::Player& owner, Roster& state )
  {
    if( state.party && state.party == owner.getPartyId() && getPartyMgr().getParty( state.party ) )
      getPartyMgr().onDisband( owner );
    pruneDeparted( owner, state );
    std::swap( state.lineup, state.guests.members );
    state.guests = {};
    state.guestsActive = false;
    state.nextRosterCheck = 0;
  }
}

bool OfflineParty::beginDuty( Entity::Player& owner, uint8_t slots )
{
  if( !enabled )
    return true;

  auto& state = rosters[ owner.getCharacterId() ];
  if( state.inDuty || state.party != owner.getPartyId() )
    return false;

  if( slots && state.matchRequested && !owner.getPartyId() )
  {
    LivingWorld::logout( owner );
    std::swap( state.lineup, state.guests.members );
    state.guestsActive = true;
    for( size_t i = 0; i < state.companions.size(); ++i )
    {
      if( ( slots & ( 1u << i ) ) && !summon( owner, i ) )
      {
        releaseGuests( owner, state );
        return false;
      }
    }
    state.matchRequested = false;
  }
  uint8_t called = 0;
  for( size_t i = 0; i < state.companions.size(); ++i )
  {
    auto pMember = state.companions[ i ].pActor;
    if( pMember && pMember->getPartyId() == owner.getPartyId() )
      called |= 1u << i;
  }
  if( ( slots & called ) != slots )
    return false;

  state.inDuty = true;
  state.dutySlots = slots;
  state.reservedSlots = called & ~slots;
  for( size_t i = 0; i < state.companions.size(); ++i )
  {
    if( state.reservedSlots & ( 1u << i ) )
      getPartyMgr().onKick( *state.companions[ i ].pActor, owner );
    else if( auto pMember = state.companions[ i ].pActor )
      pMember->setCondition( Common::PlayerCondition::BoundByDuty );
  }
  pruneDeparted( owner, state );
  return true;
}

void OfflineParty::resetDuty( Entity::Player& owner )
{
  auto it = rosters.find( owner.getCharacterId() );
  if( it == rosters.end() || !it->second.inDuty )
    return;

  auto& state = it->second;
  state.territory = 0;
  state.pNavigation.reset();
  state.navigationPending = false;
  state.nextUpdate = 0;
  state.raiseOffered = false;
  pruneDeparted( owner, state );
  // Restore exactly the accepted duty lineup, including a member whose
  // party link was lost. Keep the extra field members in reserve until exit.
  for( size_t i = 0; i < state.companions.size(); ++i )
    if( ( state.dutySlots & ( 1u << i ) ) && !state.companions[ i ].pActor && summon( owner, i ) )
      state.companions[ i ].pActor->setCondition( Common::PlayerCondition::BoundByDuty );
  for( auto& companion : state.companions )
  {
    auto pMember = companion.pActor;
    if( !pMember )
      continue;
    companion.detach();
    owner.freePlayerSpawnId( pMember->getId() );
    companion.visible = false;
    companion.clearEffects();
    companion.raisePendingUntil = 0;
    companion.returnAt = 0;
    pMember->setBoundEncounterId( 0 );
    pMember->Chara::setPos( owner.getPos(), false );
    pMember->setRot( owner.getRot() );
    pMember->setStatus( Common::ActorStatus::Idle );
    pMember->resetHp();
    pMember->resetMp();
    pMember->setTp( 1000 );
  }
}

void OfflineParty::endDuty( Entity::Player& owner )
{
  auto it = rosters.find( owner.getCharacterId() );
  if( it == rosters.end() || !it->second.inDuty )
    return;

  auto& state = it->second;
  resetDuty( owner );
  state.inDuty = false;
  state.dutySlots = 0;
  for( size_t i = 0; i < state.companions.size(); ++i )
  {
    if( auto pMember = state.companions[ i ].pActor )
      pMember->removeCondition( Common::PlayerCondition::BoundByDuty );
    if( state.reservedSlots & ( 1u << i ) )
      summon( owner, i );
  }
  state.reservedSlots = 0;
  if( state.guestsActive )
  {
    rememberGuests( owner, state.guests );
    releaseGuests( owner, state );
  }
  state.nextRosterCheck = 0;
}

void OfflineParty::logout( Entity::Player& owner )
{
  LivingWorld::logout( owner );
  auto it = rosters.find( owner.getCharacterId() );
  if( it == rosters.end() )
    return;
  for( size_t i = 0; i < it->second.companions.size(); ++i )
  {
    auto& companion = it->second.companions[ i ];
    if( companion.pActor && !companion.departureUntil )
    {
      if( auto mgr = Common::Service< Manager::FreeCompanyMgr >::get().lock() )
        mgr->noteCompanionLogout( owner, companion.pActor->getId() );
    }
    companion.finishDeparture( owner, FIRST_COMPANION_ID + i );
    companion.detach();
    companion.clearEffects();
  }
  if( it->second.party && owner.getPartyId() == it->second.party && getPartyMgr().getParty( it->second.party ) )
    getPartyMgr().onDisband( owner );
  rosters.erase( it );
}
