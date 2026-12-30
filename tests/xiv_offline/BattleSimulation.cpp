#include "TestSuites.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <set>
#include <Service.h>
#include <Random/RNGMgr.h>
#include "SimulationClock.h"
#include <Util/Util.h>
#include <Util/UtilMath.h>
#include <Actor/Player.h>
#include <Action/Action.h>
#include <StatusEffect/StatusEffect.h>
#include <Encounter/Encounter.h>
#include <Manager/ActionMgr.h>
#include <Manager/EventMgr.h>
#include <Manager/PlayerMgr.h>
#include <Manager/TaskMgr.h>
#include <Manager/TerritoryMgr.h>
#include <Manager/WarpMgr.h>
#include <Territory/InstanceObjectCache.h>
#include <Script/ScriptMgr.h>
#include <Territory/QuestBattle.h>
#include <Navi/NaviProvider.h>
#include <xiv_offline/CompanionCombat.h>

using namespace Sapphire;
using namespace Sapphire::World;

namespace
{
  class TaskScope
  {
  public:
    TaskScope() : m_previous( Common::Service< Manager::TaskMgr >::get().lock() )
    {
      Common::Service< Manager::TaskMgr >::set();
    }

    ~TaskScope() { Common::Service< Manager::TaskMgr >::set( m_previous ); }

  private:
    std::shared_ptr< Manager::TaskMgr > m_previous;
  };

  struct Intermission
  {
    uint32_t boss;
    uint16_t scene;
    uint32_t warpRange;
    std::vector< uint32_t > openingTargets;
    std::vector< uint32_t > requiredSpawns;
  };

  enum class Goal
  {
    ClearOnce,
    ClearEveryAttempt,
    DefeatBeforeTransition
  };

  struct Scenario
  {
    uint32_t quest;
    uint16_t battle;
    const char* timeline;
    uint8_t sequence;
    std::vector< uint32_t > targets;
    Intermission transition{};
    Tests::Equipment equipment{};
    std::vector< uint32_t > rotation;
    uint32_t openingDelayMs = 0;
    Goal goal = Goal::ClearOnce;
    Common::ClassJob job = Common::ClassJob::Lancer;
    uint8_t level = 0;
    uint8_t completionSequence = 0;
  };

  struct Result
  {
    uint32_t elapsed{};
    uint32_t minimumHp{};
    uint32_t damage{};
    uint32_t recovery{};
    uint32_t swings{};
    uint32_t requests{};
    uint32_t skills{};
    bool cleared{};
    uint32_t firstDefeat{};
    uint32_t openingDamage{};
    uint32_t intermission{};
    std::set< uint32_t > spawns;
    uint32_t firstPoison{};
    uint32_t supportArrival{};
    uint32_t maxHp{};
    std::map< uint32_t, std::set< uint32_t > > casts;
    std::map< uint32_t, std::set< uint32_t > > statuses;
    uint32_t attackPower{};
    uint32_t defence{};
    uint32_t magicDefence{};
    uint32_t physicalHit{};
    uint32_t magicHit{};
    uint32_t protectedAt{};
  };

  // Run a close-range rotation with the live action and integrity paths. The
  // fixture supplies movement and targeting during the measured stage.
  bool simulate( const Scenario& scenario, Result& result )
  {
    TaskScope tasksForAttempt;
    auto& exd = Common::Service< Data::ExdData >::ref();
    auto& territories = Common::Service< Manager::TerritoryMgr >::ref();
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    auto& players = Common::Service< Manager::PlayerMgr >::ref();
    auto& tasks = Common::Service< Manager::TaskMgr >::ref();
    auto pQuest = exd.getRow< Excel::Quest >( scenario.quest );
    auto pZone = territories.createQuestBattle( scenario.quest, scenario.battle );
    auto pBattle = pZone ? pZone->getAsQuestBattle() : nullptr;
    if( !pBattle || !pQuest )
      return false;

    auto pPlayer = Entity::make_Player();
    pPlayer->setId( 0x10000003 );
    pPlayer->initInventory();
    pPlayer->setLookAt( Common::CharaLook::Race, 1 );
    pPlayer->setLookAt( Common::CharaLook::Gender, 0 );
    pPlayer->setLookAt( Common::CharaLook::Tribe, 1 );
    pPlayer->setClassJob( scenario.job );
    pPlayer->setLevel( scenario.level ? scenario.level : static_cast< uint8_t >( pQuest->data().ClassLevel ) );
    pPlayer->setTerritoryId( pBattle->getGuId() );
    pPlayer->setTerritoryTypeId( pBattle->getTerritoryTypeId() );
    pPlayer->setLoadingComplete( true );
    pPlayer->setTp( 1000 );
    auto& quest = pPlayer->getQuestByIndex( 0 );
    quest = Quest( static_cast< uint16_t >( scenario.quest ), scenario.sequence, 0 );

    const auto director = pBattle->getDirectorId();
    pBattle->onBeforePlayerZoneIn( *pPlayer );
    pBattle->onPlayerZoneIn( *pPlayer );
    Tests::equipAdventurer( *pPlayer, scenario.equipment );
    pBattle->onInitDirector( *pPlayer );
    events.eventStart( *pPlayer, pPlayer->getId(), director, Event::EventHandler::EnterTerritory, 1, 0 );
    pBattle->onEnterTerritory( *pPlayer, director, 0, 0 );
    auto scene = [ & ]( uint16_t id ) {
      events.handleReturnEventScene( *pPlayer, director, id, 0, 0, {} );
    };
    // Nouveau Riche goes straight into combat and returns after the victory banner.
    const bool directBattle = scenario.battle == 13;
    if( directBattle )
      events.checkEvent( *pPlayer, director );
    else
      scene( 1 );
    const auto start = Common::Util::getTimeMs();
    pBattle->onUpdate( start );
    Tests::SimulationClock::Scope clock( start + pBattle->instanceStartDelay );
    pBattle->onUpdate( Common::Util::getTimeMs() );
    scene( 60000 );
    auto pEncounter = pBattle->getEncounter( scenario.timeline );
    if( !pEncounter || !pPlayer->getEquippedWeapon() )
      return false;

    pEncounter->update( Common::Util::getTimeMs() );
    const auto& transition = scenario.transition;
    bool opening = !transition.openingTargets.empty();
    // Acknowledge the scene and warp where a game client normally would.
    const auto finishIntermission = [ & ]() {
      auto pWarp = Common::Service< InstanceObjectCache >::ref().getPopRangeInfo( transition.warpRange );
      if( !pWarp || !pPlayer->getEvent( director ) || !pBattle->getBNpcs().empty() )
        return false;
      scene( transition.scene );
      if( !pPlayer->hasCondition( Common::PlayerCondition::BetweenAreas ) )
        return false;
      pPlayer->setConnected( true );
      tasks.update( Common::Util::getTimeMs() );
      clock.advance( 1000 );
      tasks.update( Common::Util::getTimeMs() );
      if( Common::Util::distance( pPlayer->getPos(), pWarp->m_pos ) > 0.1f ||
          !Common::Service< Manager::WarpMgr >::ref().finishWarp( *pPlayer ) )
        return false;
      clock.advance( 100 );
      pBattle->onUpdate( Common::Util::getTimeMs() );
      pEncounter->update( Common::Util::getTimeMs() );
      return pEncounter->getBNpc( scenario.targets.front() ) != nullptr;
    };
    if( transition.boss && !opening )
    {
      // Isolated later-stage measurements skip the preceding fight.
      auto pBoss = pEncounter->getBNpc( transition.boss );
      if( !pBoss )
        return false;
      pBoss->setHp( 0 );
      for( int i = 0; i < 2; ++i )
      {
        clock.advance( 100 );
        pEncounter->update( Common::Util::getTimeMs() );
      }
      if( !finishIntermission() )
        return false;
    }

    // Ambient actions iterate the territory's players, including in solo duties.
    pBattle->pushActor( pPlayer );
    std::vector< Entity::BNpcPtr > actors;
    CompanionCombat::Recasts recasts;
    result.maxHp = pPlayer->getMaxHp();
    result.minimumHp = pPlayer->getHp();
    result.attackPower = pPlayer->getStatValue( Common::BaseParam::AttackPower );
    result.defence = pPlayer->getStatValue( Common::BaseParam::Defense );
    result.magicDefence = pPlayer->getStatValue( Common::BaseParam::MagicDefense );
    const auto& firstTargets = opening ? transition.openingTargets : scenario.targets;
    auto pInitialTarget = pEncounter->getBNpc( firstTargets.front() );
    const auto probe = [ & ]( Common::ActionType type ) {
      return Math::CalcStats::calcBNpcDamageTaken( *pInitialTarget, *pPlayer, 100, static_cast< uint8_t >( type ) );
    };
    if( pInitialTarget )
    {
      result.physicalHit = probe( Common::ActionType::Slashing );
      result.magicHit = probe( Common::ActionType::Magical );
    }
    const auto sampleHp = [ & ]( uint32_t before ) {
      const auto hp = pPlayer->getHp();
      result.minimumHp = std::min( result.minimumHp, hp );
      if( hp < before )
        result.damage += before - hp;
      else
        result.recovery += hp - before;
    };
    uint64_t nextAction = 0;
    // Whole-duty runs use the same deadline as QuestBattle::onUpdate.
    const uint64_t limit = opening ? pBattle->getQuestBattleDetails()->data().LimitTime * 60000ULL : 180000ULL;
    for( ; result.elapsed < limit && pBattle->getState() == Event::Director::DutyInProgress; result.elapsed += 100 )
    {
      clock.advance( 100 );
      const auto now = Common::Util::getTimeMs();
      const auto before = pPlayer->getHp();
      tasks.update( now );
      sampleHp( before );
      if( !pPlayer->isAlive() )
      {
        pBattle->fail();
        break;
      }
      if( opening && !result.protectedAt && pPlayer->hasStatusEffect( 146 ) )
      {
        result.protectedAt = result.elapsed;
        if( !pInitialTarget || pInitialTarget->hasStatusEffect( 146 ) ||
            probe( Common::ActionType::Slashing ) >= result.physicalHit ||
            probe( Common::ActionType::Magical ) >= result.magicHit ||
            pPlayer->getStatValue( Common::BaseParam::Defense ) != result.defence * 115 / 100 ||
            pPlayer->getStatValue( Common::BaseParam::MagicDefense ) != result.magicDefence * 115 / 100 )
          return false;
      }
      if( !result.firstPoison && pPlayer->hasStatusEffect( 18 ) )
        result.firstPoison = result.elapsed;
      auto pFirst = pEncounter->getBNpc( scenario.targets.front() );
      if( result.elapsed == result.intermission + scenario.openingDelayMs + 30000 && pFirst )
        result.openingDamage = pFirst->getMaxHp() - pFirst->getHp();
      if( !result.firstDefeat && pFirst && !pFirst->isAlive() )
        result.firstDefeat = result.elapsed;
      pEncounter->update( now );
      if( pBattle->getState() != Event::Director::DutyInProgress )
        break;

      if( opening && pPlayer->getEvent( director ) && pBattle->getBNpcs().empty() )
      {
        for( auto& pActor : actors )
          pActor->clearInRangeSet();
        actors.clear();
        pPlayer->clearInRangeSet();
        if( !finishIntermission() )
          return false;
        opening = false;
        result.intermission = result.elapsed;
        continue;
      }

      for( const auto& [ id, pActor ] : pBattle->getBNpcs() )
      {
        if( std::find( actors.begin(), actors.end(), pActor ) != actors.end() )
          continue;
        pActor->addInRangeActor( pPlayer );
        pPlayer->addInRangeActor( pActor );
        for( auto& pOther : actors )
        {
          pActor->addInRangeActor( pOther );
          pOther->addInRangeActor( pActor );
        }
        actors.push_back( pActor );
        result.spawns.insert( pActor->getLayoutId() );
      }
      for( auto& pActor : actors )
      {
        if( !pActor->isAlive() )
          continue;
        if( auto pCast = pActor->getCurrentAction() )
        {
          if( scenario.battle == 95 && pActor->getLayoutId() == 5072088 && pCast->getId() == 120 )
          {
            auto ally = pCast->getTargetChara();
            if( !ally || !pActor->isFriendly( *ally ) || ally == pPlayer )
              return false;
          }
          result.casts[ pActor->getLayoutId() ].insert( pCast->getId() );
        }
        if( pActor->isFriendly( *pPlayer ) )
        {
          if( !opening && !result.supportArrival )
            result.supportArrival = result.elapsed;
          for( const auto& [ slot, pEffect ] : pActor->getStatusEffectMap() )
            result.statuses[ pActor->getLayoutId() ].insert( pEffect->getId() );
        }
        pActor->Chara::update( now );
        auto pTarget = pActor->hateListGetHighest();
        if( !pTarget || pActor->hasAction() )
          continue;

        // Mirror StateCombat when a wave loses its current target.
        if( !pTarget->isAlive() || pTarget->getTerritoryId() != pActor->getTerritoryId() )
        {
          pActor->deaggro( pTarget );
          continue;
        }

        // Approximate travel on open ground so distant reinforcements must
        // close the gap before landing a swing or reaching healing range.
        pActor->face( pTarget->getPos() );
        const auto distance = Common::Util::distance( pActor->getPos(), pTarget->getPos() );
        const auto reach = pTarget->getRadius() + pActor->getNaviTargetReachedDistance() + 3.5f;
        if( distance > reach )
        {
          if( !pActor->hasFlag( Entity::Immobile ) )
          {
            const auto offset = pTarget->getPos() - pActor->getPos();
            const auto step = std::min( distance, pActor->getRunSpeed() * 0.1f );
            pActor->setPos( pActor->getPos() + offset * ( step / distance ), false );
          }
        }
        else
        {
          pActor->processGambits( now );
          if( !pActor->hasFlag( Entity::AutoAttackDisabled ) )
            pActor->autoAttack( pTarget );
        }
      }

      const auto beforeTick = pPlayer->getHp();
      pPlayer->Chara::update( now );
      sampleHp( beforeTick );
      if( result.elapsed < result.intermission + scenario.openingDelayMs )
        continue;
      for( auto layout : opening ? transition.openingTargets : scenario.targets )
      {
        auto pEnemy = pEncounter->getBNpc( layout );
        if( !pEnemy || !pEnemy->isAlive() || pEnemy->hasFlag( Entity::Untargetable ) )
          continue;
        if( pPlayer->getTargetId() != pEnemy->getId() )
        {
          const auto enemyPos = pEnemy->getPos();
          auto position = enemyPos;
          position.z += 2.f;
          // A fixed +Z approach can put the simulated player behind a wall.
          // Keep the same melee distance and let normal action checks decide each hit.
          const auto nav = pZone->getNaviProvider();
          if( nav && !nav->visible( position, enemyPos, pEnemy->getId() ) )
          {
            constexpr int steps = 16;
            constexpr float pi = 3.14159265358979323846f;
            for( int step = 1; step < steps; ++step )
            {
              const float angle = 2.f * pi * step / steps;
              auto candidate = enemyPos;
              candidate.x += 2.f * std::sin( angle );
              candidate.z += 2.f * std::cos( angle );
              if( nav->visible( candidate, enemyPos, pEnemy->getId() ) )
              {
                position = candidate;
                break;
              }
            }
          }
          pPlayer->setPos( position, false );
          pPlayer->face( pEnemy->getPos() );
          pPlayer->setTargetId( pEnemy->getId() );
          pPlayer->setStance( Common::Active );
          pPlayer->setAutoattack( true );
        }
        const auto swing = pPlayer->getLastAttack();
        players.onUpdate( *pPlayer, now );
        if( swing != pPlayer->getLastAttack() )
          ++result.swings;

        if( now >= nextAction )
        {
          const auto id = scenario.rotation.empty() ?
            CompanionCombat::selectAttack( *pPlayer, *pEnemy, recasts, now ) :
            scenario.rotation[ result.skills % scenario.rotation.size() ];
          if( id )
          {
            auto pAction = exd.getRow< Excel::Action >( id );
            if( !pAction )
              return false;
            const auto& data = pAction->data();
            const auto previous = pPlayer->getLastAttack();
            ++result.requests;
            const auto target = id == 166 || id == 3581 ? pPlayer->getId() : pEnemy->getId();
            const bool accepted = actions.handleTargetedAction( *pPlayer, id, target, 0 );
            if( pPlayer->getLastAttack() != previous )
              return false;
            if( !accepted )
            {
              // Wait for resources without consuming a combo step or starting a recast.
              nextAction = now + 600;
              break;
            }
            const auto category = static_cast< Common::ActionCategory >( data.Category );
            recasts[ data.RecastGroup ] = now + Math::CalcStats::actionTimeMs( *pPlayer, category, data.RecastTime * 100 );
            nextAction = scenario.rotation.empty() ? now + 600 : recasts[ data.RecastGroup ];
            ++result.skills;
          }
        }
        break;
      }
    }

    for( auto layout : transition.requiredSpawns )
      if( !result.spawns.count( layout ) )
      {
        Logger::error( "{} missing opening actor {}", scenario.timeline, layout );
        return false;
      }
    if( scenario.goal == Goal::DefeatBeforeTransition &&
        ( pPlayer->isAlive() || pBattle->getState() != Event::Director::DutyFailed || result.intermission ||
          !pBattle->getBNpcs().empty() || quest.getSeq() != scenario.sequence || !result.damage ) )
    {
      Logger::error( "{} expected an opening defeat after {} ms, HP {}, damage {}, transition at {} ms",
                     scenario.timeline, result.elapsed, pPlayer->getHp(), result.damage, result.intermission );
      return false;
    }
    result.cleared = pBattle->getState() == Event::Director::DutyFinished;
    if( result.cleared )
    {
      if( !directBattle )
        scene( 60001 );
      auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
      const auto expected = scenario.completionSequence ? scenario.completionSequence : scenario.sequence + 1;
      if( !scripts.onDutyComplete( *pBattle, *pPlayer ) || quest.getSeq() != expected )
        return false;
    }
    else if( pBattle->getState() == Event::Director::DutyInProgress )
      pBattle->fail();
    if( pPlayer->getEvent( director ) )
      events.eventFinish( *pPlayer, director, 1 );
    for( auto& pActor : actors )
      pActor->clearInRangeSet();
    pPlayer->clearInRangeSet();
    pBattle->removeActor( pPlayer );
    territories.removeTerritoryInstance( pBattle->getGuId() );
    return true;
  }
}

bool Tests::simulateQuestBattles()
{
  const Tests::Equipment lanceGear{ 1821, 0, 2665, 3022, 3539, 3967, 3321, 3772, 0, 0, 4092, 4422 };
  const Scenario scenarios[] = {
    { 66276, 13, "NouveauRiche", 6, { 4293092, 4293093, 4293095, 4293110, 4293109, 4293111, 4293099, 4293096 },
      {}, {}, { 75, 78 }, 0, Goal::ClearEveryAttempt, Common::ClassJob::Lancer, 0, 255 },
    // At the quest level with standard gear and Spinning Edge / Gust Slash.
    { 65662, 90, "StrayintotheShadows", 6, { 5032415, 5032416, 5032417, 5032445, 5032447 },
      {}, {}, { 2240, 2242 }, 0, Goal::ClearEveryAttempt, Common::ClassJob::Rogue, 0, 7 },
    { 65680, 91, "StifledScreams", 5, { 5041156, 5041169, 5041160, 5041168, 5041172, 5041171 },
      {}, {}, { 2240, 2242 }, 0, Goal::ClearEveryAttempt, Common::ClassJob::Rogue, 0, 255 },
    { 65681, 92, "SlavetotheCode", 1, { 5039760, 5039758, 5039769, 5039767, 5039765, 5039764 },
      {}, {}, { 2240, 2242 }, 0, Goal::ClearEveryAttempt, Common::ClassJob::Rogue, 0, 255 },
    { 65682, 93, "GrinnersintheMist", 7, { 5042744, 5045558, 5045543, 5045559, 5045696, 5045697, 5045705 },
      {}, {}, { 2240, 2242 }, 0, Goal::ClearEveryAttempt, Common::ClassJob::Rogue, 0, 8 },
    { 65684, 94, "SweetSorrows", 5, { 5047099, 5047100, 5047777, 5047778, 5047781, 5047780 },
      {}, {}, { 2240, 2242 }, 0, Goal::ClearEveryAttempt, Common::ClassJob::Rogue, 0, 6 },
    { 65691, 95, "CloyingVictory", 1, { 5072084, 5072088, 5072110, 5072115, 5072762, 5072763, 5072764, 5072146, 5072145 },
      {}, {}, { 2240, 2242 }, 0, Goal::ClearEveryAttempt, Common::ClassJob::Rogue, 0, 255 },
    { 65749, 96, "MyFirstMudra", 3, { 5032996, 5032997, 5033011, 5033008, 5033009, 5032995 },
      {}, {}, { 2240, 2242 }, 0, Goal::ClearEveryAttempt, Common::ClassJob::Ninja, 0, 255 },
    { 65665, 15, "SpiritholdBroken", 3, { 3869528 } },
    { 65697, 14, "LeiasLegacy", 3, { 2319772, 2319771, 2319773, 2319770 } },
    // Level 14 quest gear, True Thrust / Vorpal Thrust and time to acquire
    // the gargoyle after the intermission. No potions or manual dodges.
    { 65983, 12, "ToGuardaGuardian", 2, { 4089338, 3854784 }, { 4089289, 6, 3803262 },
      lanceGear, { 75, 78 }, 5000, Goal::ClearEveryAttempt },
    { 65983, 12, "ToGuardaGuardian", 2, { 4089338, 3854784 }, { 4089289, 6, 3803262 },
      {}, {}, 2000, Goal::ClearEveryAttempt, Common::ClassJob::Archer, 18 },
    { 65983, 12, "ToGuardaGuardian", 2, { 4089338, 3854784 },
      { 4089289, 6, 3803262, { 4089289 }, { 4089289 } }, {}, {}, 2000, Goal::ClearEveryAttempt, Common::ClassJob::Archer, 18 },
    // Stop attacking after the vanguard. Incoming damage must cause an actual
    // defeat, clear the actors and leave the original quest step available.
    { 65983, 12, "ToGuardaGuardian", 2, { 4089338, 3854784 },
      { 4089289, 6, 3803262, { 4089296, 4089297, 4089298, 4089292, 4089293, 4089294 },
        { 3803263, 3803264, 4089325, 3803269, 3803267, 3803268 } }, lanceGear, { 75, 78 }, 5000, Goal::DefeatBeforeTransition },
    // Play through both paths with ordinary attacks and retain HP, TP and recasts across the warp.
    { 65983, 12, "ToGuardaGuardian", 2, { 4089338, 3854784 },
      { 4089289, 6, 3803262, { 4089289 }, { 4089289 } }, lanceGear, { 75, 78 }, 5000, Goal::ClearEveryAttempt },
    { 65983, 12, "ToGuardaGuardian", 2, { 4089338, 3854784 },
      { 4089289, 6, 3803262, { 4089296, 4089297, 4089298, 4089292, 4089293, 4089294,
                               4089325, 3803269, 3803267, 3803268, 3803263, 3803264, 4089330, 4089289 },
        { 3803263, 3803264, 4089325, 3803269, 3803267, 3803268, 4089330 } },
      lanceGear, { 75, 78 }, 5000, Goal::ClearEveryAttempt }
  };
  std::ofstream report( "log/battle-simulation.csv" );
  report << "quest,timeline,attempt,seed,clear,duration_ms,incoming_hp,recovered_hp,swings,action_requests,minimum_hp,job,max_hp,poison_ms,support_ms,first_defeat_ms,"
            "attack_power,defence,magic_defence,physical_per_100,magic_per_100,stage_target_damage_30s,intermission_ms,actors_spawned,initial_target,accepted_actions,protect_ms,expect_defeat\n";
  Tests::SimulationClock::Scope clock( Common::Util::getTimeMs() );
  constexpr int attempts = 5;
  bool passed = true;
  for( const auto& scenario : scenarios )
  {
    const auto& opening = scenario.transition.openingTargets;
    const bool expectDefeat = scenario.goal == Goal::DefeatBeforeTransition;
    const auto firstTarget = opening.empty() ? scenario.targets.front() : opening.front();
    int clears = 0;
    for( int attempt = 1; attempt <= attempts; ++attempt )
    {
      const auto seed = scenario.quest * 10 + attempt;
      Common::Service< Common::Random::RNGMgr >::ref().getRNGEngine()->seed( seed );
      Result result;
      if( !simulate( scenario, result ) )
      {
        Logger::error( "{} simulation failed to run", scenario.timeline );
        return false;
      }
      report << scenario.quest << ',' << scenario.timeline << ',' << attempt << ',' << seed << ',' << result.cleared << ','
             << result.elapsed << ',' << result.damage << ',' << result.recovery << ',' << result.swings << ','
             << result.requests << ',' << result.minimumHp << ',' << static_cast< int >( scenario.job ) << ','
             << result.maxHp << ',' << result.firstPoison << ',' << result.supportArrival << ',' << result.firstDefeat << ','
             << result.attackPower << ',' << result.defence << ',' << result.magicDefence << ','
             << result.physicalHit << ',' << result.magicHit << ',' << result.openingDamage << ','
             << result.intermission << ',' << result.spawns.size() << ',' << firstTarget << ',' << result.skills << ',' << result.protectedAt << ',' << expectDefeat << std::endl;
      if( scenario.goal == Goal::ClearEveryAttempt && !result.cleared )
      {
        Logger::error( "{} seed {} failed after {} ms, minimum HP {}, transition at {} ms",
                       scenario.timeline, seed, result.elapsed, result.minimumHp, result.intermission );
        passed = false;
      }
      if( scenario.battle == 95 && !result.casts[ 5072088 ].count( 120 ) )
      {
        Logger::error( "Bloody Executioner healer never cast Cure in seed {}", seed );
        return false;
      }
      if( scenario.battle == 12 && !opening.empty() && scenario.job == Common::ClassJob::Lancer &&
          ( result.protectedAt < 3000 || result.protectedAt >= scenario.openingDelayMs ||
            !result.casts[ 4089305 ].count( 123 ) || !result.casts[ 4089305 ].count( 120 ) ) )
      {
        Logger::error( "Miraudont failed to cast Protect or Cure in seed {}", seed );
        return false;
      }
      if( scenario.battle == 12 && result.cleared )
      {
        const auto& mage = result.casts[ 3854784 ];
        const auto& forms = result.statuses[ 4018837 ];
        if( ( !scenario.transition.openingTargets.empty() && !result.intermission ) ||
            !result.openingDamage || result.firstPoison <= result.intermission ||
            result.firstPoison >= result.supportArrival || result.supportArrival >= result.firstDefeat ||
            !mage.count( 141 ) || !mage.count( 146 ) || !mage.count( 147 ) ||
            !forms.count( 107 ) || !forms.count( 108 ) || !forms.count( 109 ) ||
            !result.casts[ 4018839 ].count( 120 ) || !result.statuses[ 4018839 ].count( 168 ) )
        {
          Logger::error( "{} seed {} missing Poison, rescue, spells, forms or barrier", scenario.timeline, seed );
          return false;
        }
      }
      if( result.cleared && result.swings && result.skills && result.damage )
        ++clears;
      clock.advance( result.elapsed + 20000 );
    }
    if( expectDefeat )
    {
      Logger::info( "{} verified defeat and cleanup in {} attempts", scenario.timeline, attempts );
      continue;
    }
    Logger::info( "{} simulated combat clears {}/{} (job {}, initial target {})", scenario.timeline, clears, attempts,
                  static_cast< uint8_t >( scenario.job ), firstTarget );
    if( !clears || ( scenario.goal == Goal::ClearEveryAttempt && clears != attempts ) )
      passed = false;
    else
      recordCoverage( scenario.quest, Coverage::Combat );
  }
  return passed && report.good();
}
