#include "BattleBuddy.h"
#include "FreeCompany/FcBonuses.h"
#include "xiv_offline/MonsterRewards.h"
#include "BNpc.h"
#include "Player.h"
#include "Manager/ActionMgr.h"
#include "Action/Action.h"
#include "Action/ActionLut.h"
#include "Manager/PartyMgr.h"
#include "Manager/TerritoryMgr.h"
#include "Network/Util/PacketUtil.h"
#include "Territory/Territory.h"
#include <Database/DatabaseDef.h>
#include <Exd/ExdData.h>
#include <Navi/NaviProvider.h>
#include <Network/CommonActorControl.h>
#include <Service.h>
#include <Util/Util.h>
#include <Util/UtilMath.h>
#include <cmath>
#include <vector>

using namespace Sapphire;
using namespace Sapphire::Entity;
using namespace Sapphire::Network::ActorControl;
using namespace Sapphire::World::Manager;

namespace
{
  constexpr auto BuddyUnlock = Common::UnlockEntry::Companion;
  constexpr uint32_t ThavnairianOnion = 8166;
  constexpr uint32_t ReaganPepper = 7799;
  constexpr uint64_t SummonDuration = 30 * 60 * 1000;

  TerritoryPtr currentZone( Player& player )
  {
    return Common::Service< TerritoryMgr >::ref().getTerritoryByGuId( player.getTerritoryId() );
  }

  bool runsSummonTimer( Player& player, Territory& zone )
  {
    auto info = zone.getTerritoryTypeInfo();
    return info && info->data().IntendedUse == TerritoryMgr::OpenWorld && !player.getCurrentMount();
  }

  bool canAppear( Player& player, Territory& zone )
  {
    if( !runsSummonTimer( player, zone ) || !player.isAlive() || !player.hasReward( BuddyUnlock ) )
    {
      return false;
    }
    auto party = Common::Service< PartyMgr >::ref().getParty( player.getPartyId() );
    return !party || party->PartyCount < 8;
  }

  void sendCommand( Player& player, uint32_t change, BattleBuddy::Command stance, uint32_t id )
  {
    Network::Util::Packet::sendActorControlSelf( player, player.getId(), ReceiveBuddyCommand, change, stance, 1, id );
  }

  unsigned lineCost( unsigned level ) { return level * ( level + 1 ) / 2; }

  unsigned earnedPoints( unsigned rank )
  {
    if( rank <= 10 )
      return lineCost( rank );
    // Ten points per rank through 16, then 11, 12, 13 and 14.
    return 55 + ( rank - 10 ) * 10 + ( rank > 16 ? lineCost( rank - 16 ) : 0 );
  }

  unsigned spentPoints( const BattleBuddy::Progress& progress )
  {
    unsigned spent = 0;
    for( auto level : progress.skills )
      spent += lineCost( level );
    return spent;
  }
}

uint8_t BattleBuddy::Progress::points() const
{
  const auto earned = earnedPoints( rank );
  return static_cast< uint8_t >( earned - std::min( earned, spentPoints( *this ) ) );
}

uint32_t BattleBuddy::Progress::nextRankExp() const
{
  if( rank >= cap || rank >= 20 )
    return 0;
  auto row = Common::Service< Data::ExdData >::ref().getRow< Excel::BuddyRank >( rank );
  return row ? row->data().RankUpExp : 0;
}

bool BattleBuddy::Progress::gain( uint32_t amount )
{
  if( !amount || !nextRankExp() )
    return false;
  uint64_t total = static_cast< uint64_t >( exp ) + amount;
  while( const auto needed = nextRankExp() )
  {
    if( total < needed )
    {
      exp = static_cast< uint32_t >( total );
      return true;
    }
    total -= needed;
    ++rank;
  }
  exp = 0;
  return true;
}

bool BattleBuddy::Progress::train( uint32_t line )
{
  if( line >= skills.size() || skills[ line ] >= 10 || points() <= skills[ line ] )
    return false;
  ++skills[ line ];
  return true;
}

bool BattleBuddy::Progress::feed( uint32_t item )
{
  if( item == ThavnairianOnion && rank == cap && cap < 20 )
    ++cap;
  else if( item == ReaganPepper && spentPoints( *this ) )
    skills = {};
  else
    return false;
  return true;
}

void BattleBuddy::restore( Progress saved )
{
  saved.cap = std::clamp< uint8_t >( saved.cap, 10, 20 );
  saved.rank = std::min( saved.rank, saved.cap );
  const auto needed = saved.nextRankExp();
  saved.exp = needed ? std::min( saved.exp, needed - 1 ) : 0;
  for( auto& level : saved.skills )
    level = std::min< uint8_t >( level, 10 );
  if( spentPoints( saved ) > earnedPoints( saved.rank ) )
    saved.skills = {};
  m_progress = saved;
}

bool BattleBuddy::learnBarding( Player& player, Db::Transaction& tx, uint16_t key )
{
  const auto& owned = m_progress.barding;
  if( !key || key >= owned.size() * 8 )
  {
    return false;
  }

  const auto mask = static_cast< uint8_t >( 1u << ( key % 8 ) );
  if( owned[ key / 8 ] & mask )
  {
    return false;
  }

  auto next = owned;
  next[ key / 8 ] |= mask;
  if( tx.execute( Db::CHARA_UP_BUDDY_POSSESSION, std::vector< uint8_t >( next.begin(), next.end() ),
                  player.getCharacterId(), std::vector< uint8_t >( owned.begin(), owned.end() ) ) != 1 )
  {
    return false;
  }

  player.afterCommit( [this, &player, next, key]
  {
    m_progress.barding = next;
    Network::Util::Packet::sendActorControlSelf( player, player.getId(), SetBuddyPossession, key );
  } );
  return true;
}

void BattleBuddy::sendStatus( Player& player, bool refreshTimer ) const
{
  // The summon timer survives transfers even while the actor is out of the zone.
  const auto now = m_pausedAt ? m_pausedAt : Common::Util::getTimeMs();
  const auto remaining = m_expiresAt > now ? ( m_expiresAt - now ) / 10 : 0;
  Network::Util::Packet::sendActorControlSelf( player, player.getId(), UpdateBuddyStatus, remaining != 0, refreshTimer,
                                               static_cast< uint32_t >( remaining ), m_progress.exp, m_progress.rank, m_progress.points() );
}

void BattleBuddy::syncSkills( Player& player ) const
{
  const auto& skills = m_progress.skills;
  Network::Util::Packet::sendActorControlSelf( player, player.getId(), SetBuddySkillLine,
                                              skills[ Defense ], skills[ Attack ], skills[ Healing ] );
  sendStatus( player, false );
}

void BattleBuddy::onKill( Player& player, const BNpc& enemy, uint32_t baseExp, uint32_t chainBonus )
{
  if( !active() || !baseExp || !player.isAlive() || player.getCurrentMount() ||
      player.getTerritoryId() != enemy.getTerritoryId() || !player.hasReward( BuddyUnlock ) ||
      Common::Util::getTimeMs() >= m_expiresAt )
    return;
  auto zone = currentZone( player );
  auto bird = zone ? zone->getActiveBNpcByEntityId( m_actorId ) : nullptr;
  if( !bird || !bird->isAlive() || bird->getBuddyOwner().get() != &player ||
      Common::Util::distance( bird->getPos(), enemy.getPos() ) > 100.f )
    return;
  // Share the field kill rate, excluding rested, armoury and other player bonuses.
  // The bird still has its level at kill time if the owner just leveled.
  const int gap = bird->getLevel() - enemy.getLevel();
  if( gap > 10 )
    return;
  if( gap > 0 )
    baseExp = std::max( 1u, static_cast< uint32_t >( uint64_t( baseExp ) * ( 11 - gap ) / 11 ) );
  // The bird uses its own Buddy FC action, never the owner's Battle bonus.
  const uint32_t buddyBonus = chainBonus + World::FcBonuses::value( player, World::FcBonuses::Buddy );
  const auto gained = World::withMonsterBonus( baseExp, buddyBonus );
  if( !m_progress.gain( gained ) )
    return;
  Network::Util::Packet::sendActorControlSelf( player, player.getId(), LogExperienceGain,
                                               m_actorId, gained, buddyBonus, enemy.getId() );
  sendStatus( player, false );
}

bool BattleBuddy::train( Player& player, uint32_t line )
{
  if( !player.hasReward( BuddyUnlock ) || !m_progress.train( line ) )
    return false;
  if( auto zone = currentZone( player ); active() && zone )
    if( auto bird = zone->getActiveBNpcByEntityId( m_actorId ); bird && bird->getBuddyOwner().get() == &player )
      applyTraits( player, *bird );
  syncSkills( player );
  Network::Util::Packet::sendActorControlSelf( player, player.getId(), LearnBuddySkill, line, m_progress.skills[ line ] );
  return true;
}

bool BattleBuddy::feed( Player& player, uint32_t item )
{
  if( !player.hasReward( BuddyUnlock ) )
  {
    return false;
  }

  auto zone = currentZone( player );
  if( item == ThavnairianOnion && ( !active() || !zone || !canAppear( player, *zone ) ||
                                    Common::Util::getTimeMs() >= m_expiresAt ) )
  {
    return false;
  }

  auto bird = active() && zone ? zone->getActiveBNpcByEntityId( m_actorId ) : nullptr;
  if( active() && ( !bird || bird->getBuddyOwner().get() != &player || !bird->isAlive() ) )
  {
    return false;
  }
  if( !m_progress.feed( item ) )
  {
    return false;
  }

  if( item == ThavnairianOnion )
  {
    // The profile stores extra ranks. The announcement shows the new maximum.
    Network::Util::Packet::sendActorControlSelf( player, player.getId(), SetBuddyRankCap, m_progress.cap - 10, m_progress.cap );
    return true;
  }

  if( bird )
  {
    if( auto action = bird->getCurrentAction() )
    {
      action->interrupt();
      bird->setCurrentAction( nullptr );
    }
    applyTraits( player, *bird );
  }
  syncSkills( player );
  return true;
}

void BattleBuddy::applyTraits( Player& player, BNpc& bird ) const
{
  // 3.3 Trait rows 128-145. Rebuild from unmodified stats on each purchase/reset.
  const auto& line = m_progress.skills;
  const auto defense = line[ Defense ], attack = line[ Attack ], healing = line[ Healing ];
  const auto vitality = ( defense >= 3 ) * 10 + ( defense >= 9 ) * 10 + ( attack >= 3 ) * 5 +
                        ( healing >= 3 ) * 5 + ( healing >= 9 ) * 5;
  const auto strength = ( defense >= 2 ) * 5 + ( defense >= 8 ) * 5 + ( attack >= 2 ) * 5 + ( attack >= 8 ) * 10;
  const auto mind = ( healing >= 2 ) * 10 + ( healing >= 8 ) * 15;
  unsigned accuracy = 0, critical = 0;
  for( auto level : line )
  {
    accuracy += level >= 5 ? 5 : 0;
    critical += level >= 6 ? 15 : 0;
  }
  bird.calculateStats();
  using Common::BaseParam;
  auto boost = [&]( BaseParam stat, unsigned percent ) {
    bird.setStatValue( stat, bird.getStatValue( stat ) * ( 100 + percent ) / 100 );
  };
  boost( BaseParam::Strength, strength );
  boost( BaseParam::Vitality, vitality );
  boost( BaseParam::AttackPower, strength );
  boost( BaseParam::Mind, mind );
  boost( BaseParam::HealingMagicPotency, mind );
  boost( BaseParam::CriticalHit, critical );
  boost( BaseParam::Accuracy, accuracy );
  const auto oldMax = bird.getMaxHp();
  bird.setBuddyMaxHp( player.getMaxHp() * ( 100 + vitality ) / 100 );
  if( bird.getMaxHp() != oldMax && !bird.getInRangePlayerIds().empty() )
  {
    Network::Util::Packet::sendHudParam( bird );
    Common::Service< PartyMgr >::ref().refreshBuddy( player );
  }
}

bool BattleBuddy::summon( Player& player )
{
  auto zone = currentZone( player );
  if( m_expiresAt || !zone || !canAppear( player, *zone ) )
    return false;

  const auto now = Common::Util::getTimeMs();
  m_expiresAt = now + SummonDuration;
  m_stance = Free;
  spawn( player, *zone, now );
  return true;
}

void BattleBuddy::spawn( Player& player, Territory& zone, uint64_t now )
{
  auto info = std::make_shared< Common::BNpcCacheEntry >();
  info->BaseId = 952;
  info->NameId = 780;
  info->Level = player.getEffectiveLevel();
  info->ActiveType = 1;
  info->WanderingRange = 1;
  info->x = player.getPos().x;
  info->y = player.getPos().y;
  info->z = player.getPos().z;
  info->rotation = player.getRot();
  // Place the bird beside its owner if there is walkable ground there.
  if( auto nav = zone.getNaviProvider() )
  {
    auto point = nav->findNearestPosition( info->x + 1.8f * std::cos( info->rotation ),
                                           info->z - 1.8f * std::sin( info->rotation ) );
    if( std::abs( point.y - info->y ) < 1.f && Common::Util::distance( point, player.getPos() ) < 2.5f )
    {
      info->x = point.x;
      info->y = point.y;
      info->z = point.z;
    }
  }
  m_actorId = zone.getNextActorId();
  auto bird = std::make_shared< BNpc >( m_actorId, info, zone, player.getMaxHp(), Common::BNpcType::Friendly );
  // This actor follows commands, without a roaming or monster combat controller.
  bird->setBuddyOwner( player.getAsPlayer() );
  applyTraits( player, *bird );
  bird->setFlag( NoRoam );
  // Hidden until the owner receives the summon effect. Later viewers
  // receive the normal visible spawn without replaying the animation.
  bird->setDisplayFlags( 0x28 );
  m_nextUpdate = now;
  m_nextAttack = now + 1000;
  // The client counts the remaining time in hundredths of a second.
  sendStatus( player, true );
  sendCommand( player, UINT32_MAX, m_stance, m_actorId );
  zone.pushActor( bird );
  bird->setDisplayFlags( 0 );
  Network::Util::Packet::sendActorControl( bird->getInRangePlayerIds(), m_actorId, PlaySpawnTimeline, 1, 142 );
  Network::Util::Packet::sendActorControl( bird->getInRangePlayerIds(), m_actorId, ToggleNameHidden, 1 );
  Common::Service< PartyMgr >::ref().refreshBuddy( player );
}

void BattleBuddy::leave( Player& player, Territory& zone )
{
  if( m_expiresAt && !m_pausedAt && ( !player.isLoadingComplete() || !runsSummonTimer( player, zone ) ) )
  {
    m_pausedAt = Common::Util::getTimeMs();
  }
  if( !active() )
  {
    return;
  }
  auto bird = zone.getActiveBNpcByEntityId( m_actorId );
  if( bird && bird->getBuddyOwner().get() == &player )
  {
    // The owner can already have zoned or lost enmity. Retarget any
    // remaining attackers before removing the companion from the world.
    for( const auto& actor : bird->getInRangeActors() )
      if( auto enemy = actor->getAsBNpc(); enemy && enemy->hateListHasActor( bird ) )
        enemy->deaggro( bird );
    for( const auto& [ id, slot ] : player.getActorIdToHateSlotMap() )
      if( auto enemy = zone.getActiveBNpcByEntityId( id ); enemy && enemy->hateListHasActor( bird ) )
        enemy->deaggro( bird );
    bird->hateListClear();
    zone.removeActor( bird );
  }
  m_actorId = Common::INVALID_GAME_OBJECT_ID;
  Common::Service< PartyMgr >::ref().refreshBuddy( player );
}

void BattleBuddy::withdraw( Player& player )
{
  if( active() )
  {
    Network::Util::Packet::sendActorControl( player, m_actorId, WithdrawFromBattle, 1 );
  }
  else
  {
    Network::Util::Packet::sendActorControlSelf( player, player.getId(), LogCompanionWithdrawal );
  }
  m_expiresAt = 0;
  m_pausedAt = 0;
  sendStatus( player, true );
  sendCommand( player, UINT32_MAX, Withdraw, m_actorId );
  m_stance = Withdraw;
  if( auto zone = currentZone( player ) )
    leave( player, *zone );
  m_actorId = Common::INVALID_GAME_OBJECT_ID;
}

void BattleBuddy::handleCommand( Player& player, uint32_t command )
{
  if( !player.hasReward( BuddyUnlock ) || command < Withdraw || command > Healer )
    return;
  if( command == Withdraw )
    return withdraw( player );
  auto zone = currentZone( player );
  if( !active() || !zone || !canAppear( player, *zone ) )
    return;
  auto bird = zone->getActiveBNpcByEntityId( m_actorId );
  if( !bird || !bird->isAlive() || bird->getBuddyOwner().get() != &player )
    return;
  if( auto action = bird->getCurrentAction(); action && m_stance != command )
  {
    action->interrupt();
    bird->setCurrentAction( nullptr );
  }
  m_stance = static_cast< Command >( command );
  m_nextUpdate = 0;
  const auto slot = Common::Service< PartyMgr >::ref().refreshBuddy( player );
  sendCommand( player, slot, m_stance, m_actorId );
}

bool BattleBuddy::trySkill( Player& player, BNpc& bird, const BNpcPtr& target, uint64_t now )
{
  if( m_stance == Follow || now < m_nextSkill || bird.getCurrentAction() )
    return false;

  using namespace World::Action;
  using Mod = Common::ParamModifier;
  using Flag = Common::StatusEffectFlag;
  const auto& skill = m_progress.skills;
  const auto canUse = [&]( Line line, Command stance ) { return skill[ line ] && ( m_stance == Free || m_stance == stance ); };

  // BuddySkill teaches actions at 1/4/7/10, with descending IDs per line.
  // Action has zero recast for these commands. Space decisions separately
  // from auto-attacks and throttle each ability per companion.
  const auto cast = [&]( uint32_t id, Chara& recipient, uint32_t cooldown ) {
    auto& ready = m_skillReady[ id - 817 ];
    if( now < ready )
      return false;
    ActionEntry action{};
    action.targetFilter = Common::TargetFilter::Enemies;
    action.aggroModifier = 1.f;
    auto status = [&]( uint16_t effect, uint32_t duration, bool harmful ) -> StatusEntry& {
      auto& entry = action.statuses.target.emplace_back();
      entry.id = effect;
      entry.duration = duration;
      entry.flag = static_cast< uint32_t >( harmful ? Flag::DebuffCategory : Flag::BuffCategory ) |
                   static_cast< uint32_t >( Flag::RemoveOnDeath );
      return entry;
    };
    const auto healing = bird.hasStatusEffect( 238 ) ? 130 : 100;
    switch( id )
    {
      case 817: case 820: action.potency = 150; action.aggroModifier = 5.f; break;
      case 818:
        status( 195, 15000, false ).modifiers.push_back( { Mod::DamageTakenPercent, -15 } );
        break;
      case 819:
        action.potency = 130;
        status( 9, 12000, true );
        break;
      case 821: action.potency = 170; break;
      case 822:
        action.potency = 130;
        status( 2, 5000, true ).flag |= static_cast< uint32_t >( Flag::LockActions ) |
          static_cast< uint32_t >( Flag::LockControl ) | static_cast< uint32_t >( Flag::LockMovement );
        break;
      case 823:
        action.potency = 130;
        status( 236, 18000, true ).modifiers.push_back( { Mod::TickDamage, 20 } );
        break;
      case 824: action.potency = 150; break;
      case 825: action.curePotency = 150 * healing / 100; break;
      case 826: status( 238, 30000, false ); break;
      case 827: action.curePotency = 300 * healing / 100; break;
      case 828:
        status( 237, 18000, false ).modifiers.push_back( { Mod::TickHeal, 25 * healing / 100 } );
        break;
      default: return false;
    }
    if( id == 818 || id >= 825 )
      action.targetFilter = Common::TargetFilter::Allies;
    if( !Common::Service< ActionMgr >::ref().handleTargetedAction( bird, id, recipient.getId(), 0, 0, &action ) )
      return false;
    ready = now + cooldown;
    m_nextSkill = now + 3000;
    return true;
  };

  if( canUse( Healing, Healer ) )
  {
    Chara* patient = nullptr;
    unsigned lowest = 90, wounded = 0;
    auto consider = [&]( Chara& ally ) {
      if( !ally.isAlive() || !ally.getMaxHp() || !bird.canResolveAction( ally ) )
        return;
      const auto distance = Common::Util::distance( bird.getPos(), ally.getPos() );
      const auto percent = 100ull * ally.getHp() / ally.getMaxHp();
      if( percent < 80 && distance <= 10.f )
        ++wounded;
      if( percent < lowest && distance <= 30.f )
      {
        lowest = static_cast< unsigned >( percent );
        patient = &ally;
      }
    };
    consider( bird );
    for( const auto& actor : bird.getActionTargets( false ) )
      if( auto ally = actor->getAsPlayer(); ally && ( ally.get() == &player ||
          ( player.getPartyId() && player.getPartyId() == ally->getPartyId() ) ) )
        consider( *ally );
    if( patient )
    {
      if( lowest < 45 && skill[ Healing ] >= 4 && cast( 827, *patient, 4000 ) )
        return true;
      if( wounded >= 2 && skill[ Healing ] >= 10 && cast( 825, bird, 9000 ) )
        return true;
      if( skill[ Healing ] >= 7 && !bird.hasStatusEffect( 238 ) && cast( 826, bird, 60000 ) )
        return true;
      if( !patient->hasStatusEffect( 237 ) && cast( 828, *patient, 9000 ) )
        return true;
      if( lowest >= 45 && lowest < 75 && skill[ Healing ] >= 4 && cast( 827, *patient, 4000 ) )
        return true;
    }
  }

  if( !target || Common::Util::distance( bird.getPos(), target->getPos() ) > 3.f + target->getRadius() )
    return false;
  bird.face( target->getPos() );
  const bool defend = canUse( Defense, Defender );
  const bool attack = canUse( Attack, Attacker );
  const bool crowd = player.getActorIdToHateSlotMap().size() > 1;
  if( defend && skill[ Defense ] >= 7 && target->getTargetId() == bird.getId() && cast( 818, bird, 60000 ) )
    return true;
  if( attack && skill[ Attack ] >= 7 && target->getCurrentAction() && !target->getRank() && cast( 822, *target, 20000 ) )
    return true;
  if( crowd && defend && skill[ Defense ] >= 10 && cast( 817, bird, 12000 ) )
    return true;
  if( crowd && attack && skill[ Attack ] >= 10 && cast( 821, bird, 12000 ) )
    return true;
  if( attack && skill[ Attack ] >= 4 && !target->hasStatusEffect( 236 ) && cast( 823, *target, 18000 ) )
    return true;
  if( defend && skill[ Defense ] >= 4 && !target->hasStatusEffect( 9 ) && cast( 819, *target, 18000 ) )
    return true;
  if( attack && cast( 824, *target, 6000 ) )
    return true;
  if( defend && cast( 820, *target, 6000 ) )
    return true;
  return attack && skill[ Attack ] >= 7 && !target->getRank() && cast( 822, *target, 20000 );
}

void BattleBuddy::update( Player& player, uint64_t now )
{
  if( !m_expiresAt || now < m_nextUpdate )
    return;
  if( ( m_pausedAt ? m_pausedAt : now ) >= m_expiresAt || !player.hasReward( BuddyUnlock ) )
  {
    return withdraw( player );
  }

  m_nextUpdate = now + 200;
  auto zone = currentZone( player );
  if( !zone || !player.isLoadingComplete() )
  {
    return;
  }
  if( m_pausedAt && runsSummonTimer( player, *zone ) )
  {
    m_expiresAt = now + ( m_expiresAt - m_pausedAt );
    m_pausedAt = 0;
  }
  if( !canAppear( player, *zone ) )
    return leave( player, *zone );
  if( !active() )
    return spawn( player, *zone, now );
  auto bird = zone->getActiveBNpcByEntityId( m_actorId );
  if( !bird || !bird->isAlive() || bird->getBuddyOwner().get() != &player )
    return withdraw( player );
  if( bird->getLevel() != player.getEffectiveLevel() )
    return leave( player, *zone );

  // Never engage merely because the owner has selected a non-hostile NPC.
  BNpcPtr target;
  if( m_stance != Follow && m_stance != Healer )
  {
    for( const auto& [ id, slot ] : player.getActorIdToHateSlotMap() )
    {
      auto enemy = zone->getActiveBNpcByEntityId( id );
      if( !enemy || !enemy->isAlive() || enemy->hasFlag( Untargetable | Invisible ) ||
          !player.isHostile( *enemy ) || !player.canResolveAction( *enemy ) ||
          Common::Util::distance( player.getPos(), enemy->getPos() ) > 25.f )
        continue;
      target = enemy;
      if( m_stance == Defender ? enemy->getTargetId() == player.getId() : id == player.getTargetId() )
        break;
    }
  }
  const auto& destination = target ? target->getPos() : player.getPos();
  const float range = target ? 2.f + target->getRadius() : 3.f;
  const auto distance = Common::Util::distance( bird->getPos(), destination );
  const auto targetId = target ? target->getId() : Common::INVALID_GAME_OBJECT_ID64;
  if( bird->getTargetId() != targetId )
    bird->setTargetId( targetId );

  auto nav = zone->getNaviProvider();
  if( bird->getCurrentAction() || trySkill( player, *bird, target, now ) )
  {
    if( nav && bird->getAgentId() != -1 && bird->getNaviIsPathing() )
    {
      nav->resetMoveTarget( bird->getAgentId() );
      bird->setNaviIsPathing( false );
    }
    return;
  }
  if( distance > range )
  {
    if( !nav || bird->getAgentId() == -1 || distance > 40.f )
    {
      if( nav && bird->getAgentId() != -1 )
        bird->setAgentId( nav->updateAgentPosition( bird->getAgentId(), player.getPos(), bird->getRadius(), bird->getRunSpeed() ) );
      bird->warpTo( player.getPos() );
      return;
    }
    nav->setMoveTarget( bird->getAgentId(), destination );
    bird->moveTo( destination, range );
    return;
  }
  if( nav && bird->getAgentId() != -1 && bird->getNaviIsPathing() )
  {
    nav->resetMoveTarget( bird->getAgentId() );
    bird->setNaviIsPathing( false );
  }
  if( target && now >= m_nextAttack && !bird->getCurrentAction() )
  {
    bird->face( destination );
    Common::Service< ActionMgr >::ref().handleTargetedAction( *bird, 871, target->getId(), 0, 100 );
    m_nextAttack = now + ( m_progress.skills[ Attack ] >= 9 ? 2700 : 3000 );
  }
}
