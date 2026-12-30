#include "TestSuites.h"
#include <Quest/BattleLeve.h>
#include "SimulationClock.h"
#include <Database/DatabaseDef.h>
#include <Inventory/Item.h>
#include <AI/Controller/Controller.h>
#include <AI/Fsm/Condition.h>
#include <xiv_offline/OfflineRules.h>
#include <Network/CommonActorControl.h>
#include <Quest/QuestRequirements.h>
#include "Action/Action.h"
#include "Action/ActionLut.h"
#include "Action/CommonAction.h"
#include "Manager/ActionMgr.h"
#include "Manager/ItemMgr.h"
#include "StatusEffect/StatusEffect.h"
#include "Math/CalcStats.h"
#include "Notifications/PlayerEvents.h"

#include <Actor/Player.h>
#include <xiv_offline/OfflinePartyInternal.h>
#include <Navi/NaviProvider.h>
#include <Actor/BNpc.h>
#include <Actor/CombatDamage.h>
#include <Logging/Logger.h>
#include <Service.h>
#include <Util/Util.h>
#include <Util/UtilMath.h>
#include <Actor/EventObject.h>
#include <Encounter/Encounter.h>
#include <Event/EventDefs.h>
#include <Event/SceneFlags.h>
#include <Manager/EventMgr.h>
#include <Manager/PlayerMgr.h>
#include <Manager/MapMgr.h>
#include <Network/PacketWrappers/PlayerSetupPacket.h>
#include <Network/PacketWrappers/QuestUpdatePacket.h>
#include <Network/PacketWrappers/NpcSpawnPacket.h>
#include <Network/GameConnection.h>
#include <Network/Hive.h>
#include <Manager/QuestMgr.h>
#include <Manager/TerritoryMgr.h>
#include <Manager/TaskMgr.h>
#include <Manager/WarpMgr.h>
#include <Network/PacketWrappers/ConditionPacket.h>
#include <Network/PacketWrappers/InitZonePacket.h>
#include <Network/PacketWrappers/WarpPacket.h>
#include <Network/PacketWrappers/ActorCastPacket.h>
#include <Script/ScriptMgr.h>
#include <Script/NativeScriptMgr.h>
#include <Exd/ExdData.h>
#include <Territory/QuestBattle.h>
#include <Territory/InstanceObjectCache.h>
#include <DatCategories/InstanceObjectParser.h>
#include <unordered_set>

using namespace Sapphire;
using namespace Sapphire::World;

namespace Sapphire::World::Tests
{
  static bool testQuestBattle( uint32_t questId, uint16_t battleId, const char* key, uint8_t entry, bool wipe,
                               bool clearEscort = false, uint8_t expectedSequence = 0,
                               const std::vector< std::vector< uint32_t > >& waves = {}, bool earlyKill = false )
  {
    auto& mgr = Common::Service< Manager::TerritoryMgr >::ref();
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    auto failed = [ & ]( int line ) {
      Logger::error( "Quest battle {} smoke check failed at line {}", battleId, line );
      return false;
    };
    auto pZone = mgr.createQuestBattle( questId, battleId );
    auto pBattle = pZone ? pZone->getAsQuestBattle() : nullptr;
    if( !pBattle || pBattle->getQuestId() != questId )
      return failed( __LINE__ );

    struct TestPlayer : Entity::Player {
      TestPlayer()
      {
        m_maxHp = 100;
        m_maxMp = 100;
      }
    };
    auto pPlayer = std::make_shared< TestPlayer >();
    pPlayer->setId( 0x10000001 );
    const bool summoner = ( battleId >= 79 && battleId <= 82 ) || battleId == 148 || battleId == 149;
    const auto job = summoner ? Common::ClassJob::Summoner : Common::ClassJob::Lancer;
    pPlayer->setClassJob( job );
    pPlayer->setLevel( 20 );
    pPlayer->setTerritoryId( pBattle->getGuId() );
    pPlayer->setTerritoryTypeId( pBattle->getTerritoryTypeId() );
    pPlayer->setHp( 100 );
    pPlayer->setLoadingComplete( true );
    const bool shadows = battleId == 11;
    const bool leia = battleId == 14;
    const bool copper = battleId == 44;
    const bool inferno = battleId == 45;
    const bool spirithold = battleId == 15;
    const bool gladiator = battleId == 19;
    const bool grotto = battleId == 35;
    const bool sultantree = battleId == 37;
    auto& quest = pPlayer->getQuestByIndex( 0 );
    quest = World::Quest( static_cast< uint16_t >( questId ), entry, 0 );

    const auto director = pBattle->getDirectorId();
    pBattle->onBeforePlayerZoneIn( *pPlayer );
    pPlayer->initInventory();
    pPlayer->setLookAt( Common::CharaLook::Tribe, 1 );
    if( shadows )
    {
      if( wipe )
        pPlayer->setLevel( 5 );
      Common::Service< Manager::PlayerMgr >::ref().sendZoneInSetup( *pPlayer );
      if( pPlayer->getEffectiveLevel() != ( wipe ? 5 : 9 ) || pPlayer->getLevel() != ( wipe ? 5 : 20 ) )
        return failed( __LINE__ );
    }
    else
      pBattle->onPlayerZoneIn( *pPlayer );
    pBattle->onInitDirector( *pPlayer );
    events.eventStart( *pPlayer, pPlayer->getId(), director, Event::EventHandler::EnterTerritory, 1, 0 );
    pBattle->onEnterTerritory( *pPlayer, director, 0, 0 );
    auto scene = [ & ]( uint16_t id ) {
      events.handleReturnEventScene( *pPlayer, director, id, 0, 0, {} );
    };
    const bool classBattle = battleId == 17 || battleId == 54 || battleId == 56 || battleId == 75;
    if( battleId == 18 )
    {
      auto intro = pPlayer->getEvent( director );
      if( !intro || !intro->isCutscene() || !intro->acceptsReturn( 1 ) || pBattle->getEObjByBaseId( 2001851 ) )
        return failed( __LINE__ );
      if( !( Event::sceneFlags( director, 1, 0 ) & INVIS_EOBJ ) ||
          !( Event::sceneFlags( director, 10, 0 ) & INVIS_EOBJ ) ||
          ( Event::sceneFlags( questId, 17, 0 ) & INVIS_EOBJ ) )
        return failed( __LINE__ );
      scene( 10 ); // a late ending cannot consume the opening
      if( !intro->acceptsReturn( 1 ) )
        return failed( __LINE__ );
    }
    const bool recordedIntro = classBattle || battleId == 18 || battleId == 16 || battleId == 76 || battleId == 107 || battleId == 109 ||
                               battleId == 112 || battleId == 114 || battleId == 115 || battleId == 134;
    if( gladiator || ( !waves.empty() && !recordedIntro ) )
      events.checkEvent( *pPlayer, director );
    else
      scene( 1 );
    auto now = Common::Util::getTimeMs();
    pBattle->onUpdate( now );
    now += pBattle->instanceStartDelay;
    pBattle->onUpdate( now );
    scene( 60000 );
    auto pEncounter = pBattle->getEncounter( key );
    if( !pEncounter || pBattle->getState() != Event::Director::DutyInProgress )
      return failed( __LINE__ );
    const auto definition = Encounter::EncounterDefinition::load( std::string( "questbattles/" ) + key );
    if( definition.version != 31 || definition.participants.empty() )
      return failed( __LINE__ );
    const auto support = definition.dutySupport.find( pPlayer->getRole() );
    if( battleId == 12 && ( support == definition.dutySupport.end() || support->second.statusId != 1041 ) )
      return failed( __LINE__ );
    if( support != definition.dutySupport.end() &&
        ( !pPlayer->hasStatusEffect( support->second.statusId ) ||
          pPlayer->getModifier( Common::ParamModifier::MissingHpRegen ) != support->second.missingHpRegen ||
          std::abs( pPlayer->getModifier( Common::ParamModifier::DamageTakenPercent ) -
                    ( 1.f + support->second.damageTaken / 100.f ) ) > 0.001f ) )
      return failed( __LINE__ );
    // Sample the real attack and mitigation calculations against a character at quest level.
    // Keep this separate from the actor whose HP is manipulated to test the duty triggers.
    const auto pQuest = Common::Service< Data::ExdData >::ref().getRow< Excel::Quest >( questId );
    auto pTarget = std::make_shared< Entity::Player >();
    pTarget->initInventory();
    pTarget->setLookAt( Common::CharaLook::Tribe, 1 );
    pTarget->setClassJob( gladiator ? Common::ClassJob::Gladiator : job );
    pTarget->setLevel( static_cast< uint8_t >( pQuest->data().ClassLevel ) );
    pTarget->calculateStats();
    const auto targetHp = Math::CalcStats::calculateMaxHp( *pTarget );
    std::unordered_set< uint32_t > checked;
    uint32_t maxHit = 0;
    bool validStats = true;
    auto advance = [ & ]( uint64_t delta = 100 ) {
      now += delta;
      pEncounter->update( now );
      for( const auto& npc : definition.participants )
      {
        auto pNpc = pEncounter->getBNpc( npc.layoutId );
        if( !pNpc && ( battleId == 114 || battleId == 115 ) )
          pNpc = pBattle->getActiveBNpcByLayoutId( npc.layoutId );
        if( !pNpc || !checked.insert( npc.layoutId ).second )
          continue;
        if( !pNpc->getMaxHp() || ( npc.hp && pNpc->getMaxHp() != npc.hp ) ||
            ( definition.instanceOwned && pNpc->getDirectorId() != director ) )
        {
          Logger::error( "{} layout {} expected {} HP, got {}", key, npc.layoutId, npc.hp, pNpc->getMaxHp() );
          validStats = false;
        }
        if( npc.type == Common::BNpcType::Enemy )
        {
          Action::Action attack( pNpc, 7, 0 );
          attack.init();
          auto damage = attack.calcDamage( Action::ActionLut::getEntry( 7 ).potency ).first;
          const auto type = static_cast< uint8_t >( std::abs( attack.getActionData()->data().AttackType ) );
          damage = Math::CalcStats::calcBNpcDamageTaken( *pNpc, *pTarget, damage, type );
          if( !damage || damage >= targetHp )
            validStats = false;
          maxHit = std::max( maxHit, damage );
        }
      }
    };
    auto actor = [ & ]( uint32_t layout ) { return pEncounter->getBNpc( layout ); };
    auto defeat = [ & ]( std::initializer_list< uint32_t > layouts ) {
      for( auto layout : layouts )
      {
        auto pNpc = actor( layout );
        if( !pNpc )
          return false;
        pNpc->setHp( 0 );
      }
      return true;
    };
    advance();
    if( battleId == 18 && !wipe )
    {
      auto boss = actor( 3872242 );
      if( !boss )
        return failed( __LINE__ );
      const auto origin = boss->getPos();
      const Common::Vector3 forward{ 0.f, 0.f, 3.f };
      pPlayer->setPos( origin + forward, false );
      pBattle->pushActor( pPlayer );
      pPlayer->addInRangeActor( boss );
      boss->addInRangeActor( pPlayer );
      SimulationClock::Scope clock( now );
      auto& tasks = Common::Service< Manager::TaskMgr >::ref();
      uint64_t previousStart = 0;
      for( unsigned turn = 0; turn < 5; ++turn )
      {
        const auto id = turn % 2 ? 482u : 445u;
        pPlayer->setPos( origin + forward, false );
        for( int tick = 0; tick < 32 && !boss->hasAction(); ++tick )
        {
          clock.advance( 500 );
          advance( 500 );
        }
        if( previousStart && now < previousStart + 10000 )
          return failed( __LINE__ );
        previousStart = now;
        auto cast = boss->getCurrentAction();
        if( !cast || cast->isInterrupted() || cast->getId() != id || !cast->getCastTime() )
          return failed( __LINE__ );
        auto hits = [&]( Common::Vector3 position ) {
          pPlayer->setPos( position, false );
          std::vector< Entity::CharaPtr > affected;
          cast->snapshotAffectedActors( affected );
          return std::find( affected.begin(), affected.end(), pPlayer ) != affected.end();
        };
        if( hits( origin + Common::Vector3{ 0.f, 0.f, 15.f } ) ||
            hits( origin - forward ) != ( id == 482 ) || !hits( origin + forward ) )
          return failed( __LINE__ );
        // Stand in the first circle and dodge the second. Both must
        // finish through the actual action clock and free the next cleave.
        const bool dodge = turn == 3;
        if( dodge )
          pPlayer->setPos( origin + Common::Vector3{ 0.f, 0.f, 15.f }, false );
        const auto hp = pPlayer->getHp();
        const auto displayed = cast->getDisplayedCastTime();
        if( !displayed || displayed >= cast->getCastTime() )
          return failed( __LINE__ );
        clock.advance( displayed );
        now += displayed;
        boss->processActions();
        if( !boss->hasAction() || cast->isInterrupted() )
          return failed( __LINE__ );
        const auto remaining = cast->getCastTime() - displayed + 1;
        clock.advance( remaining );
        now += remaining;
        boss->processActions();
        tasks.update( now );
        clock.advance( 2000 );
        now += 2000;
        tasks.update( now );
        if( boss->hasAction() || boss->isFacingLocked() || cast->isInterrupted() ||
            ( dodge ? pPlayer->getHp() != hp : pPlayer->getHp() >= hp ) )
          return failed( __LINE__ );
        pPlayer->setHp( 100 );
      }
      Logger::info( "Clay golem opening, three True Grit hits, Plaincracker hit, dodge and recovery passed" );
    }
    // Heavensward fixtures alternate layout groups with objective (0) and HP (1) gates.
    if( battleId == 102 || battleId == 103 || battleId == 110 || battleId == 113 ||
        ( battleId >= 116 && battleId <= 133 ) || ( battleId >= 135 && battleId <= 147 ) || battleId == 150 )
    {
      if( wipe && earlyKill )
      {
        // Losing a protected actor must fail the duty even with a healthy player.
        auto ally = actor( 5821944u );
        if( !ally || !pPlayer->isFriendly( *ally ) )
          return failed( __LINE__ );
        ally->setHp( 0 );
        advance();
      }
      else if( wipe )
      {
        pPlayer->setHp( 0 );
        pBattle->onUpdate( now + 1 );
      }
      else for( const auto& group : waves )
      {
        if( group.front() == 0 )
        {
          const auto index = group.at( 1 );
          auto object = pBattle->getEObjByName( "Objective" + std::to_string( index ) );
          if( !object || object->getPermissionInvisibility() || pBattle->getSequence() != index + 1 )
            return failed( __LINE__ );
          for( bool interrupt : { true, false } )
          {
            auto pos = object->getPos();
            pPlayer->setPos( pos, false );
            events.eventStart( *pPlayer, object->getId(), director, Event::EventHandler::Talk, 0, 0 );
            pBattle->onTalk( *pPlayer, director, object->getId() );
            events.checkEvent( *pPlayer, director );
            auto action = pPlayer->getCurrentAction();
            if( !action )
              return failed( __LINE__ );
            if( interrupt )
            {
              pos.x += 8.f;
              pPlayer->setPos( pos, false );
            }
            action->execute();
            pPlayer->setCurrentAction( nullptr );
            if( interrupt && ( object->getPermissionInvisibility() || pBattle->getSequence() != index + 1 ) )
              return failed( __LINE__ );
          }
        }
        else if( group.front() == 1 )
        {
          auto boss = actor( group.at( 1 ) );
          if( !boss || ( !earlyKill && !boss->isAlive() ) )
            return failed( __LINE__ );
          boss->setHp( earlyKill ? 0 : boss->getMaxHp() * ( group.at( 2 ) - 1 ) / 100 );
        }
        else
        {
          for( auto layout : group )
          {
            auto enemy = actor( layout );
            if( !enemy || ( !earlyKill && !enemy->isAlive() ) || pPlayer->isFriendly( *enemy ) || enemy->hasFlag( Entity::Untargetable ) )
              return failed( __LINE__ );
            enemy->setHp( 0 );
          }
        }
        advance();
        if( battleId == 138 )
        {
          auto rielle = actor( 5892157 );
          if( !rielle || !rielle->getController() )
            return failed( __LINE__ );
          const auto before = pBattle->getSequence();
          const auto& route = rielle->getController()->getPath();
          if( !route.m_active || !route.m_serverPathId || route.m_points.empty() )
            return failed( __LINE__ );
          const auto goal = route.m_points.back();
          for( int tick = 0; tick < 180 && pBattle->getSequence() == before; ++tick )
            rielle->getController()->update( now += 1000 );
          if( pBattle->getSequence() != before + 1 || Common::Util::distance( rielle->getPos(), goal ) > 1.f )
            return failed( __LINE__ );
          advance();
        }
      }
    }
    else if( summoner )
    {
      const auto alive = [ & ]( uint32_t layout ) {
        auto npc = actor( layout );
        return npc && npc->isAlive();
      };
      if( definition.actions.empty() || !alive( battleId == 79 ? 4300450 : battleId == 80 ? 4301700 :
                                               battleId == 81 ? 4302448 : battleId == 82 ? 4302979 :
                                               battleId == 149 ? 5919028 : 5907984 ) )
        return failed( __LINE__ );
      if( wipe )
      {
        pPlayer->setHp( 0 );
        pBattle->onUpdate( now + 1 );
      }
      else if( battleId == 149 )
      {
        const auto meditate = [ & ]( unsigned index, bool accept, bool moveAway = false ) {
          auto pocket = pBattle->getEObjByName( "Aether" + std::to_string( index ) );
          if( !pocket || ( pocket->getPermissionInvisibility() == 0 ) != accept )
            return false;
          pPlayer->setPos( pocket->getPos(), false );
          events.eventStart( *pPlayer, pocket->getId(), director, Event::EventHandler::Talk, 0, 0 );
          pBattle->onTalk( *pPlayer, director, pocket->getId() );
          events.checkEvent( *pPlayer, director );
          auto action = pPlayer->getCurrentAction();
          if( !accept )
            return !action;
          if( !action || action->getId() != 19 )
            return false;
          if( moveAway )
          {
            auto pos = pocket->getPos();
            pos.x += 6.f;
            pPlayer->setPos( pos, false );
          }
          action->execute();
          pPlayer->setCurrentAction( nullptr );
          advance();
          auto trail = pPlayer->getStatusEffectById( 908 );
          if( moveAway )
            return !trail && !pocket->getPermissionInvisibility() && pBattle->getSequence() == index + 1;
          if( index == 6 ? trail || !pPlayer->hasStatusEffect( 808 ) : !trail || trail->getParam() != index )
            return false;
          return pBattle->getSequence() == index + 2 && pocket->getPermissionInvisibility() != 0;
        };
        if( !meditate( 1, false ) || alive( 5919042 ) || !defeat( { 5919032 } ) )
          return failed( __LINE__ );
        advance();
        if( !meditate( 1, true, true ) || !meditate( 1, true ) || !meditate( 1, false ) || !defeat( { 5919042 } ) )
          return failed( __LINE__ );
        advance();
        if( !meditate( 2, true ) || !defeat( { 5919041 } ) )
          return failed( __LINE__ );
        advance();
        if( !meditate( 3, true ) || !alive( 5919046 ) || !alive( 5919047 ) || !alive( 5919048 ) ||
            ( earlyKill && !defeat( { 5919046, 5919047, 5919048 } ) ) )
          return failed( __LINE__ );
        advance(); // The director handles one trigger per tick, first the trio, then pocket four.
        if( !meditate( 6, false ) || !meditate( 4, true ) || !meditate( 5, true ) || !meditate( 6, true ) )
          return failed( __LINE__ );
        if( !alive( 5919028 ) || ( !earlyKill && !defeat( { 5919046, 5919047, 5919048 } ) ) )
          return failed( __LINE__ );
        advance();
      }
      else if( battleId == 148 )
      {
        auto chalice = actor( 5907984 );
        auto comet = actor( 5907988 );
        if( !alive( 5907988 ) || !alive( 5920798 ) || !comet->hasFlag( Entity::Invisible ) )
          return failed( __LINE__ );
        advance( 20500 );
        if( !chalice->getCurrentAction() || chalice->getCurrentAction()->isInterrupted() ||
            chalice->getCurrentAction()->getId() != 4841 )
          return failed( __LINE__ );
        chalice->setCurrentAction( nullptr );
        advance( 6200 );
        advance( 15000 );
        if( !chalice->getCurrentAction() || chalice->getCurrentAction()->isInterrupted() ||
            chalice->getCurrentAction()->getId() != 4842 )
          return failed( __LINE__ );
        chalice->setCurrentAction( nullptr );
        advance( 9000 );
        if( comet->hasFlag( Entity::Invisible ) )
          return failed( __LINE__ );
        advance( 9200 );
        // Keep the second pitch in the cast slot past the next meteor.
        // A skipped warning must not spawn a comet or move the helper.
        advance( 2800 );
        if( !chalice->getCurrentAction() || chalice->getCurrentAction()->getId() != 4841 )
          return failed( __LINE__ );
        const auto previous = comet->getPos();
        pPlayer->setPos( { previous.x + 10.f, previous.y, previous.z }, false );
        advance( 9500 );
        chalice->setCurrentAction( nullptr );
        advance( 9000 );
        if( !comet->hasFlag( Entity::Invisible ) || Common::Util::distance( previous, comet->getPos() ) > 0.f ||
            !defeat( { 5907985, 5907986, 5907987 } ) )
          return failed( __LINE__ );
        advance();
        if( !alive( 5907984 ) || !defeat( { 5907984 } ) )
          return failed( __LINE__ );
        advance();
      }
      else if( battleId == 82 )
      {
        auto tristan = actor( 4302960 );
        auto belias = actor( 4302979 );
        if( !alive( 4302960 ) || !alive( 4302979 ) || actor( 4328234 ) )
          return failed( __LINE__ );
        tristan->setHp( 4000 );
        belias->setHp( 3000 );
        advance( 1000 );
        auto supper = tristan->getCurrentAction();
        if( !supper || supper->getId() != 1348 || supper->isInterrupted() || supper->getTargetId() != belias->getId() )
          return failed( __LINE__ );
        belias->setHp( earlyKill ? 0 : 1500 );
        supper->execute();
        tristan->setCurrentAction( nullptr );
        if( belias->isAlive() || tristan->getHp() != ( earlyKill ? 4000 : 5500 ) )
          return failed( __LINE__ );
        advance();
        advance();
        if( !alive( 4328234 ) || !defeat( { 4302960, 4328234 } ) )
          return failed( __LINE__ );
        advance();
      }
      else
      {
        // Reinforcements arrive while the primal is alive. Crossing both
        // thresholds in the same update must not skip the earlier wave.
        const auto boss = battleId == 79 ? 4300450u : battleId == 80 ? 4301700u : 4302448u;
        const auto add = battleId == 79 ? 4300454u : battleId == 80 ? 4301671u : 4302452u;
        if( !alive( boss ) || actor( add ) || ( battleId == 80 && actor( 4301698 ) ) )
          return failed( __LINE__ );
        actor( boss )->setHp( actor( boss )->getMaxHp() / 4 );
        advance();
        advance();
        if( !alive( boss ) || !alive( add ) )
          return failed( __LINE__ );
        for( const auto& wave : waves )
        {
          for( auto layout : wave )
          {
            if( !alive( layout ) || !actor( layout )->hateListHasActor( pPlayer ) )
              return failed( __LINE__ );
            actor( layout )->setHp( 0 );
          }
          advance();
        }
      }
    }
    else if( classBattle )
    {
      const auto boss = battleId == 17 ? 3796294 : battleId == 54 ? 4261180 : battleId == 56 ? 4250414 : 4293124;
      if( !actor( boss ) || !actor( boss )->hateListHasActor( pPlayer ) )
        return failed( __LINE__ );
      if( wipe )
      {
        pPlayer->setHp( 0 );
        pBattle->onUpdate( now + 1 );
      }
      else
      {
        for( int i = 0; i < 105; ++i )
          advance( 1000 );
        // The taint is the objective in Wind Trial and Like Mother, Like Daughter.
        // Their captures end with several live adds.
        if( battleId == 17 || battleId == 75 )
          for( const auto& npc : definition.participants )
            if( auto enemy = actor( npc.layoutId ); enemy && npc.type == Common::BNpcType::Enemy && npc.layoutId != boss )
              enemy->setHp( 0 );
        advance();
        if( pBattle->getState() != Event::Director::DutyInProgress )
          return failed( __LINE__ );
        actor( boss )->setHp( 0 );
        advance();
      }
    }
    else if( battleId == 134 )
    {
      auto ether = actor( 5887863 );
      if( !ether || ether->getHp() != 752 || !ether->isFriendly( *pPlayer ) || actor( 5888386 ) )
        return failed( __LINE__ );
      if( wipe )
      {
        ether->setHp( 0 );
        advance();
      }
      else
      {
        for( auto percent : { 35, 75 } )
        {
          if( !defeat( { 5886546 } ) )
            return failed( __LINE__ );
          ether->setHp( 752 * percent );
          advance();
          if( !actor( 5886546 ) || !actor( 5886546 )->isAlive() ||
              !defeat( { 5922857, 5922858, 5922859 } ) || actor( 5888386 ) )
            return failed( __LINE__ );
        }
        ether->setHp( ether->getMaxHp() );
        advance();
        if( !pPlayer->getEvent( director ) || actor( 5888386 ) )
          return failed( __LINE__ );
        scene( 10001 );
        advance();
        ether = actor( 5888386 );
        if( !ether || ether->getHp() != 752 || actor( 5887863 ) )
          return failed( __LINE__ );
        for( auto percent : { 15, 55 } )
        {
          ether->setHp( 752 * percent );
          advance();
          if( !defeat( { 5958840, 5911561, 5887861, 5887860, 5887859 } ) )
            return failed( __LINE__ );
        }
        ether->setHp( 75199 );
        advance();
        if( actor( 5887930 ) || pBattle->getState() != Event::Director::DutyInProgress || !defeat( { 5886546 } ) )
          return failed( __LINE__ );
        ether->setHp( 75200 );
        advance();
        if( !defeat( { 5887930, 5888028 } ) )
          return failed( __LINE__ );
        advance();
        if( pBattle->getState() != Event::Director::DutyInProgress || !defeat( { 5886546 } ) )
          return failed( __LINE__ );
        advance();
      }
    }
    else if( battleId == 114 )
    {
      if( !defeat( { 5874137, 5874136, 5874139 } ) )
        return failed( __LINE__ );
      advance();
      advance();
      advance( 10000 );
      if( !actor( 5874291 ) || pEncounter->hasLivingSpawn( 5887399 ) )
        return failed( __LINE__ );
      advance( 1500 );
      if( !pEncounter->hasLivingSpawn( 5887399 ) || !pEncounter->hasLivingSpawn( 5887400 ) )
        return failed( __LINE__ );
      if( wipe )
      {
        pPlayer->setHp( 0 );
        pBattle->onUpdate( now + 1 );
      }
      else
      {
        actor( 5874291 )->setHp( 0 );
        advance( 24000 );
        if( !defeat( { 5874292, 5874290, 5874143 } ) )
          return failed( __LINE__ );
        advance();
        if( actor( 5874590 ) )
          return failed( __LINE__ );
        size_t puddings = 0;
        for( const auto& [ id, npc ] : pBattle->getBNpcs() )
          if( npc->getLayoutId() == 5887399 || npc->getLayoutId() == 5887400 )
          {
            ++puddings;
            npc->setHp( 0 );
          }
        if( puddings != 3 )
          return failed( __LINE__ );
        advance();
        advance();
        advance( 11500 );
        if( !defeat( { 5874592, 5874591, 5874590, 5874296, 5874293 } ) )
          return failed( __LINE__ );
        for( auto layout : { 5887401, 5887402, 5887403 } )
        {
          auto gargoyle = pBattle->getActiveBNpcByLayoutId( layout );
          if( !gargoyle )
            return failed( __LINE__ );
          gargoyle->setHp( 0 );
        }
        advance();
      }
    }
    else if( battleId == 107 || battleId == 109 || battleId == 112 || battleId == 115 )
    {
      const auto protect = battleId == 107 ? 5862336 : battleId == 109 ? 5866565 : battleId == 112 ? 5886492 : 5867712;
      if( !actor( protect ) || !actor( protect )->isFriendly( *pPlayer ) )
        return failed( __LINE__ );
      if( wipe )
      {
        actor( protect )->setHp( 0 );
        advance();
      }
      else
      {
        for( int i = 0; i < 125; ++i )
        {
          advance( 1000 );
          if( pBattle->getState() != Event::Director::DutyInProgress )
            return failed( __LINE__ );
          if( battleId == 112 && i == 50 && !actor( 5886511 ) )
            return failed( __LINE__ );
        }
        if( battleId == 112 && actor( 5886511 ) )
          return failed( __LINE__ );
        for( const auto& npc : definition.participants )
          if( auto enemy = actor( npc.layoutId ); enemy && npc.type == Common::BNpcType::Enemy )
          {
            if( !enemy->hateListHasActor( pPlayer ) )
              return failed( __LINE__ );
            enemy->setHp( 0 );
          }
        if( battleId == 115 )
        {
          advance();
          if( pBattle->getState() != Event::Director::DutyInProgress )
            return failed( __LINE__ );
          size_t beasts = 0;
          for( const auto& [ id, npc ] : pBattle->getBNpcs() )
            if( npc->getTriggerOwnerId() == actor( 5867781 )->getId() )
            {
              ++beasts;
              npc->setHp( 0 );
            }
          if( beasts != 8 )
            return failed( __LINE__ );
        }
        advance();
      }
    }
    else if( !waves.empty() )
    {
      size_t seen = 0;
      size_t allies = 0;
      for( const auto& wave : waves )
      {
        seen += wave.size();
        allies = std::count_if( definition.participants.begin(), definition.participants.end(), [&]( const auto& npc ) {
          return npc.type != Common::BNpcType::Enemy && checked.count( npc.layoutId );
        } );
        if( checked.size() != seen + allies || pBattle->getState() != Event::Director::DutyInProgress )
          return failed( __LINE__ );
        if( battleId == 61 && wave.front() == 4256791 && !wipe )
        {
          // Guillaime must apply Eye for an Eye to the wyrmhound, never to the player he is attacking.
          auto caster = actor( 4256791 );
          auto hound = actor( 4256796 );
          if( !caster || !hound || !caster->isFriendly( *hound ) || caster->isFriendly( *pPlayer ) )
            return failed( __LINE__ );
          pPlayer->setPos( caster->getPos(), false );
          pBattle->pushActor( pPlayer );
          pPlayer->addInRangeActor( caster );
          caster->addInRangeActor( pPlayer );
          caster->addInRangeActor( hound );
          hound->addInRangeActor( caster );
          advance( 600 );
          advance( 3100 );
          auto& tasks = Common::Service< Manager::TaskMgr >::ref();
          const auto impact = Common::Util::getTimeMs();
          tasks.update( impact );
          tasks.update( impact + 2000 );
          if( !hound->hasStatusEffect( 185 ) || pPlayer->hasStatusEffect( 185 ) || caster->hasStatusEffect( 185 ) )
            return failed( __LINE__ );
        }
        if( battleId == 71 && wave.front() == 4268988 && !wipe )
        {
          auto boss = actor( wave.front() );
          if( !boss )
            return failed( __LINE__ );
          pPlayer->setPos( boss->getPos(), false );
          pBattle->pushActor( pPlayer );
          pPlayer->addInRangeActor( boss );
          boss->addInRangeActor( pPlayer );
          // Five Easy Pieces. Focus requires a completed Spirit Pulse, then
          // Blast Wave waits for the full Focus cast plus the recorded delay.
          uint64_t pulse = 0, focus = 0, blast = 0;
          for( int tick = 0; tick < 60 && !blast; ++tick )
          {
            advance( 500 );
            auto cast = boss->getCurrentAction();
            if( !cast )
              continue;
            if( cast->getId() == 1094 )
              pulse = now;
            if( cast->getId() == 1095 )
            {
              if( !pulse || now < pulse + 7100 )
                return failed( __LINE__ );
              focus = now;
            }
            if( cast->getId() == 1443 )
            {
              if( !focus || now < focus + 5650 )
                return failed( __LINE__ );
              blast = now;
            }
            // Gutripper's post-cast facing lock uses wall time, independent
            // of the encounter clock. Interrupt that unrelated cone here.
            if( cast->getId() == 865 )
              cast->interrupt();
            else
              cast->execute();
            boss->setCurrentAction( nullptr );
          }
          if( !blast )
          {
            Logger::error( "Missing Blast Wave at {}, Spirit Pulse {}, Ultimate Focus {}", now, pulse, focus );
            return failed( __LINE__ );
          }
        }
        // A scripted hate entry alone does not make an ally attackable by the player.
        if( battleId == 13 )
        {
          for( auto layout : { 4293097u, 4293098u, 4293125u, 4293126u, 4293127u } )
          {
            if( layout >= 4293125 && wave.front() != 4293099 )
              continue;
            auto ally = actor( layout );
            if( !ally || !pPlayer->isFriendly( *ally ) || ally->getBNpcType() != Common::BNpcType::Friendly ||
                ally->hateListHasActor( pPlayer ) || std::none_of( wave.begin(), wave.end(), [&]( auto enemy ) {
                  auto target = actor( enemy );
                  return target && ally->hateListHasActor( target );
                } ) )
              return failed( __LINE__ );
          }
        }
        for( auto layout : wave )
        {
          auto pEnemy = actor( layout );
          if( !pEnemy || !pEnemy->isAlive() || pPlayer->isFriendly( *pEnemy ) ||
              pEnemy->getBNpcType() != Common::BNpcType::Enemy || pEnemy->hasFlag( Entity::Untargetable ) )
          {
            Logger::error( "Missing, friendly or untargetable quest enemy {}", layout );
            return failed( __LINE__ );
          }
          // Biggs reinforcements spawn over 40 yalms from their layout homes.
          // Tick through idle, combat and the would-be retreat before defeating them.
          if( battleId == 62 && seen > wave.size() )
          {
            auto ally = pEnemy->hateListGetHighest();
            if( !ally || !ally->isBattleNpc() || !ally->isFriendly( *pPlayer ) ||
                !pEnemy->hasFlag( Entity::NoDeaggro ) )
              return failed( __LINE__ );
            Entity::GameObjectPtr entity = pEnemy;
            AI::Fsm::SpawnPointDistanceGtMaxDistanceCondition retreat;
            pEnemy->removeFlag( Entity::NoDeaggro );
            const bool wouldRetreat = retreat.isConditionMet( entity );
            pEnemy->setFlag( Entity::NoDeaggro );
            if( !wouldRetreat || retreat.isConditionMet( entity ) )
              return failed( __LINE__ );
            for( auto elapsed : { 100, 200, 300 } )
              pEnemy->update( now + elapsed );
            if( pEnemy->getState() != Entity::BNpcState::Combat ||
                pEnemy->hateListGetHighest() != ally || !ally->getAsBNpc()->hateListHasActor( pEnemy ) )
              return failed( __LINE__ );
          }
          if( battleId == 59 && ( layout == 4295472 || layout == 4295470 ) )
          {
            if( !pEnemy->getHateList().empty() || pEnemy->getAgentId() != -1 )
              return failed( __LINE__ );
            const auto position = pEnemy->getPos();
            const auto facing = pEnemy->getRot();
            const auto hp = pEnemy->getHp();
            const auto playerHp = pPlayer->getHp();
            Entity::applyCombatDamage( *pEnemy, pPlayer, 1, 1, false );
            const auto origin = position + Common::Vector3{ 1.f, 0.f, 0.f };
            pEnemy->face( origin );
            pEnemy->knockback( origin, 5.f, true );
            pEnemy->autoAttack( pPlayer );
            for( auto elapsed : { 100, 1500, 4000 } )
              pEnemy->update( now + elapsed );
            if( pEnemy->getHp() + 1 != hp || !pEnemy->hateListHasActor( pPlayer ) ||
                pEnemy->getTargetId() != Common::INVALID_GAME_OBJECT_ID || pEnemy->getCurrentAction() ||
                pEnemy->getState() == Entity::BNpcState::Combat || pPlayer->getHp() != playerHp ||
                pEnemy->getRot() != facing || Common::Util::distance( position, pEnemy->getPos() ) > 0.f )
              return failed( __LINE__ );
            if( !wipe )
              Entity::applyCombatDamage( *pEnemy, pPlayer, pEnemy->getHp(), 1, false );
            continue;
          }
          if( battleId == 20 )
          {
            // Each wave starts on Aldis. Taking one opponent off him leaves the others alone.
            auto aldis = actor( 3993254 );
            if( !aldis || pEnemy->hateListGetHighest() != aldis || pEnemy->getTargetId() != aldis->getId() )
              return failed( __LINE__ );
            if( layout == wave.front() )
            {
              pEnemy->onActionHostile( pPlayer, 10 );
              if( pEnemy->hateListGetHighest() != pPlayer || pEnemy->getTargetId() != pPlayer->getId() )
                return failed( __LINE__ );
            }
          }
          else if( allies ? !pEnemy->hateListHasActor( pPlayer ) : pEnemy->hateListGetHighest() != pPlayer )
            return failed( __LINE__ );
          if( !wipe )
            pEnemy->setHp( 0 );
        }
        if( wipe )
        {
          pPlayer->setHp( 0 );
          pBattle->onUpdate( now + 1 );
          break;
        }
        advance();
      }
    }
    else if( grotto || sultantree )
    {
      const auto boss = grotto ? 4083604u : 4077147u;
      const auto ally = grotto ? 4083622u : 4077150u;
      const auto first = grotto ? 4083606u : 4077151u;
      const auto second = grotto ? 4083608u : 4077427u;
      auto pBoss = actor( boss );
      auto pAlly = actor( ally );
      if( !pBoss || !pAlly || pBoss->getMaxHp() != ( grotto ? 6196 : 10571 ) || pBoss->hateListGetHighest() != pAlly ||
          pAlly->hateListGetHighest() != pBoss || actor( first ) || actor( second ) )
        return failed( __LINE__ );

      pBoss->setHp( pBoss->getMaxHp() * ( grotto ? 75 : 70 ) / 100 );
      advance();
      if( !actor( first ) || actor( first )->getMaxHp() != 100 || actor( first )->hateListGetHighest() != pPlayer ||
          !actor( first + 1 ) || actor( second ) )
        return failed( __LINE__ );

      if( wipe )
      {
        pPlayer->setHp( 0 );
        pBattle->onUpdate( now );
      }
      else
      {
        pPlayer->setHp( 40 );
        advance( 1200 );
        if( !pAlly->getCurrentAction() || pAlly->getCurrentAction()->getId() != 120 || actor( second ) ||
            !defeat( { first, first + 1 } ) )
          return failed( __LINE__ );
        pBoss->setHp( pBoss->getMaxHp() * ( grotto ? 25 : 40 ) / 100 );
        advance();
        if( !actor( second ) || actor( second )->getMaxHp() != ( grotto ? 75 : 100 ) ||
            !defeat( { boss, second, second + 1, second + 2 } ) )
          return failed( __LINE__ );
        advance();
        if( pBattle->getState() != Event::Director::DutyInProgress || !defeat( { second + 3 } ) )
          return failed( __LINE__ );
        advance();
      }
    }
    else if( gladiator )
    {
      auto pBruce = actor( 3977801 );
      auto pEnemy = actor( 3977803 );
      if( !pBruce || !pEnemy || pEnemy->getMaxHp() != 160 || pEnemy->hateListGetHighest() != pPlayer ||
          pBruce->hasFlag( Entity::AutoAttackDisabled ) || !pBruce->hateListHasActor( pEnemy ) ||
          actor( 3977807 ) || actor( 3983981 ) )
        return failed( __LINE__ );
      pPlayer->setHp( 40 );
      if( wipe )
      {
        pEnemy->hateListAdd( pBruce, 2000 );
        advance( 1200 );
        if( pBruce->getCurrentAction() )
          return failed( __LINE__ );
        pBruce->setHp( 0 );
        advance();
      }
      else
      {
        advance( 1200 );
        if( !pBruce->getCurrentAction() || pBruce->getCurrentAction()->getId() != 120 ||
            !defeat( { 3977803, 3977804, 3977805 } ) )
          return failed( __LINE__ );
        advance();
        if( actor( 3983981 ) || !actor( 3977807 ) || !pBruce->hateListHasActor( actor( 3977807 ) ) ||
            !defeat( { 3977807, 3977808, 3977809 } ) )
          return failed( __LINE__ );
        advance();
        auto captain = actor( 3983981 );
        if( !captain || captain->getMaxHp() != 780 || !pBruce->hateListHasActor( captain ) )
          return failed( __LINE__ );
        pPlayer->setHp( 100 );
        const auto origin = captain->getPos();
        const Common::Vector3 forward{ 2.f, 0.f, 0.f };
        pPlayer->setPos( origin + forward, false );
        pBattle->pushActor( pPlayer );
        pPlayer->addInRangeActor( captain );
        captain->addInRangeActor( pPlayer );
        SimulationClock::Scope clock( now );
        auto& tasks = Common::Service< Manager::TaskMgr >::ref();
        for( unsigned turn = 0; turn < 3; ++turn )
        {
          pPlayer->setPos( origin + forward, false );
          for( int tick = 0; tick < 32 && !captain->hasAction(); ++tick )
          {
            clock.advance( 500 );
            advance( 500 );
          }
          auto cast = captain->getCurrentAction();
          if( !cast || cast->getId() != 866 || !cast->getCastTime() ||
              !cast->coversPosition( origin + forward ) || cast->coversPosition( origin - forward ) )
            return failed( __LINE__ );
          if( turn == 1 )
            pPlayer->setPos( origin - forward, false );
          const auto hp = pPlayer->getHp();
          for( auto delta : { cast->getDisplayedCastTime(), cast->getCastTime() - cast->getDisplayedCastTime() + 1u } )
          {
            clock.advance( delta );
            now += delta;
            captain->processActions();
          }
          tasks.update( now );
          clock.advance( 2000 );
          now += 2000;
          tasks.update( now );
          if( captain->hasAction() || captain->isFacingLocked() || cast->isInterrupted() ||
              ( turn == 1 ? pPlayer->getHp() != hp : pPlayer->getHp() >= hp ) )
            return failed( __LINE__ );
          pPlayer->setHp( 100 );
        }
        // Step real AI after the last hit. Moving just outside the box
        // should draw a pursuit, followed by ordinary melee from both sides.
        auto nav = pBattle->getNaviProvider();
        if( !nav )
          return failed( __LINE__ );
        pBruce->setCurrentAction( nullptr );
        captain->addInRangeActor( pBruce );
        pBruce->addInRangeActor( captain );
        const auto hp = pPlayer->getHp();
        const auto enemyHp = captain->getHp();
        pPlayer->setPos( origin + Common::Vector3{ 0.f, 0.f, 3.25f + captain->getRadius() }, false );
        for( unsigned tick = 0; tick < 120; ++tick )
        {
          clock.advance( 100 );
          now += 100;
          nav->update( 0.1f );
          captain->update( now );
          pBruce->update( now );
          tasks.update( now );
          if( pPlayer->getHp() < hp && captain->getHp() < enemyHp &&
              Common::Util::distance( captain->getPos(), pPlayer->getPos() ) <= captain->getRadius() + 3.f )
            break;
        }
        Logger::info( "Bruce and captain melee: player {} to {}, captain {} to {}, distance {}, Bruce distance {}",
                      hp, pPlayer->getHp(), enemyHp, captain->getHp(),
                      Common::Util::distance( captain->getPos(), pPlayer->getPos() ),
                      Common::Util::distance( pBruce->getPos(), captain->getPos() ) );
        if( pPlayer->getHp() >= hp || captain->getHp() >= enemyHp ||
            Common::Util::distance( captain->getPos(), pPlayer->getPos() ) > captain->getRadius() + 3.f )
          return failed( __LINE__ );
        captain->setHp( 0 );
        advance();
        advance(); // First tick of the victory schedule.
        advance( 2000 );
        if( pBattle->getState() != Event::Director::DutyInProgress || captain->isAlive() )
          return failed( __LINE__ );
        advance( 600 );
        Logger::info( "Bruce wave engagement and Cure, Heartstopper hit/dodge/recast and captain KO delay passed" );
      }
    }
    else if( spirithold )
    {
      auto pGolem = actor( 3869528 );
      if( !pGolem || pGolem->getMaxHp() != 360 || pGolem->hateListGetHighest() != pPlayer )
        return failed( __LINE__ );
      if( wipe )
      {
        pBattle->onUpdate( now + pBattle->getQuestBattleDetails()->data().LimitTime * 60000ULL );
      }
      else
      {
        // Start facing away. True Grit must aim at the player, then stay
        // locked when they dodge behind the golem during its wind-up.
        const auto origin = pGolem->getPos();
        const Common::Vector3 front{ origin.x + 3.f, origin.y, origin.z };
        const Common::Vector3 back{ origin.x - 3.f, origin.y, origin.z };
        pGolem->face( back );
        pPlayer->Chara::setPos( front, false );
        pGolem->setHp( pGolem->getMaxHp() * 60 / 100 );
        advance();
        auto pCone = pGolem->getCurrentAction();
        if( !pCone || !pCone->getCastTimeRest() || pCone->getCastTimeRest() > pCone->getCastTime() ||
            pCone->getId() != 445 || pCone->getTargetId() != pGolem->getId() ||
            !pGolem->isFacingTarget( *pPlayer ) || pCone->getRot() != pGolem->getRot() ||
            !pCone->coversPosition( front ) || pCone->coversPosition( back ) )
          return failed( __LINE__ );
        Network::Packets::WorldPackets::Server::ActorCastPacket cast( *pCone );
        if( std::abs( cast.data().Dir - PI / 2.f ) > 0.001f || cast.data().Target != pGolem->getId() ||
            pCone->getCastTime() != 4000 || cast.data().CastTime != 3.7f )
          return failed( __LINE__ );
        pPlayer->Chara::setPos( back, false );
        advance( 1000 );
        if( pCone->coversPosition( pPlayer->getPos() ) || !pCone->coversPosition( front ) )
          return failed( __LINE__ );
        pGolem->setCurrentAction( nullptr );
        pGolem->setHp( pGolem->getMaxHp() * 30 / 100 );
        advance();
        auto pCircle = pGolem->getCurrentAction();
        if( !pCircle || pCircle->getId() != 482 || !pCircle->coversPosition( front ) || !pCircle->coversPosition( back ) )
          return failed( __LINE__ );
        Logger::info( "Spirithold True Grit facing, dodge and Plaincracker coverage passed" );
        pGolem->setHp( 0 );
        advance();
      }
    }
    else if( shadows )
    {
      auto pElm = actor( 3802315 );
      auto pYda = actor( 3802271 );
      auto pPapalymo = actor( 3802272 );
      if( !pElm || !pYda || !pPapalymo || pElm->getMaxHp() != 21141 ||
          pElm->hateListGetHighest() != pYda || !actor( 4094218 ) || !actor( 4094220 ) || actor( 4094238 ) )
        return failed( __LINE__ );

      pElm->setHp( pElm->getMaxHp() * 3 / 4 );
      advance();
      auto pBulb = actor( 4094238 );
      if( !pBulb || pBulb->getMaxHp() != 300 || pBulb->hateListGetHighest() != pPlayer ||
          !actor( 4094232 ) || actor( 4094240 ) )
        return failed( __LINE__ );

      if( wipe )
      {
        pPlayer->setHp( 0 );
        pBattle->onUpdate( now );
      }
      else
      {
        pPlayer->setHp( 40 );
        advance( 1200 );
        if( !pPapalymo->getCurrentAction() || pPapalymo->getCurrentAction()->getId() != 120 ||
            actor( 4094240 ) || actor( 4094238 ) != pBulb )
          return failed( __LINE__ );
        if( !defeat( { 4094218, 4094220, 4094232, 4094233, 4094238, 4094239 } ) )
          return failed( __LINE__ );
        pElm->setHp( pElm->getMaxHp() / 2 );
        advance();
        if( actor( 4094472 ) || !defeat( { 4094474, 4094475, 4094240, 4094471 } ) )
          return failed( __LINE__ );
        pElm->setHp( pElm->getMaxHp() / 4 );
        advance();
        if( !defeat( { 4094472, 3802315 } ) )
          return failed( __LINE__ );
        advance();
        if( pBattle->getState() != Event::Director::DutyInProgress || !defeat( { 4094473 } ) )
          return failed( __LINE__ );
        advance();
      }
    }
    else if( copper || inferno )
    {
      if( wipe && copper )
      {
        pPlayer->setHp( 0 );
        pBattle->onUpdate( now );
      }
      else if( copper )
      {
        if( !defeat( { 4094987, 4094990, 4094992 } ) )
          return failed( __LINE__ );
        advance();
      }
      else
      {
        if( !actor( 4098749 ) || actor( 4098741 ) )
          return failed( __LINE__ );
        if( !defeat( { 4098775, 4098776, 4098777, 4098783, 4098784, 4098791, 4098792, 4098866, 4098871 } ) )
          return failed( __LINE__ );
        advance();
        advance();
        if( !defeat( { 4098806, 4098810, 4098819, 4098821, 4098823 } ) )
          return failed( __LINE__ );
        advance();
        advance();
        auto pHighcant = actor( 4098741 );
        if( !pHighcant || pHighcant->getMaxHp() != 11360 )
          return failed( __LINE__ );
        advance( 30000 );
        if( pBattle->getState() != Event::Director::DutyInProgress )
          return failed( __LINE__ );
        if( clearEscort )
        {
          if( !defeat( { 4098839, 4098840, 4098842, 4098886, 4098887, 4098888, 4098889 } ) )
            return failed( __LINE__ );
          advance();
        }
        else
        {
          if( wipe && !defeat( { 4098749 } ) )
            return failed( __LINE__ );
          advance( 31000 );
        }
      }
    }
    else if( leia )
    {
      auto pAlly = actor( 4097283 );
      if( !pAlly || pAlly->getBNpcNameId() != 752 || !actor( 2319770 ) ||
          actor( 2319770 )->hateListGetHighest() != pPlayer ||
          !actor( 2319771 ) || actor( 2319771 )->hateListGetHighest() != pAlly )
        return failed( __LINE__ );
      if( wipe )
      {
        pAlly->setHp( 0 );
        advance();
      }
      else
      {
        // Keep both targets in range and alternate who needs the next Cure.
        // A cast starting does not guarantee that it lands or that the caster can sustain it.
        pPlayer->setPos( pAlly->getPos(), false );
        pAlly->addInRangeActor( pPlayer );
        pPlayer->addInRangeActor( pAlly );
        auto& tasks = Common::Service< Manager::TaskMgr >::ref();
        uint32_t minHeal = pAlly->getMaxHp();
        for( uint32_t i = 0; i < 32; ++i )
        {
          pAlly->setHp( 320 );
          pPlayer->setHp( i % 2 ? 20 : 100 );
          Entity::Chara& target = i % 2 ? static_cast< Entity::Chara& >( *pPlayer ) : *pAlly;
          const auto before = target.getHp();
          advance( i ? 4500 : 1200 );
          auto pAction = pAlly->getCurrentAction();
          if( !pAction || pAction->getId() != 120 || pAction->getTargetId() != target.getId() )
            return failed( __LINE__ );

          const auto mp = pAlly->getMp();
          pAction->execute();
          pAlly->setCurrentAction( nullptr );
          const auto resultTime = Common::Util::getTimeMs();
          tasks.update( resultTime );
          tasks.update( resultTime + 1068 ); // NPC Cure, 186 recorded result/integrity pairs.
          if( pAction->isInterrupted() || pAlly->getMp() >= mp || target.getHp() <= before )
            return failed( __LINE__ );
          minHeal = std::min( minHeal, target.getHp() - before );

          // Three resource ticks per two 4.5 second Cure intervals.
          pAlly->onTick();
          if( i % 2 )
            pAlly->onTick();
        }
        Logger::info( "Kuplu sustained 32 Cures, minimum {} HP, {} MP remaining", minHeal, pAlly->getMp() );
        if( minHeal < targetHp / 5 )
          return failed( __LINE__ );
        pAlly->removeInRangeActor( *pPlayer );
        pPlayer->removeInRangeActor( *pAlly );

        // Finishing the duty must still cancel an in-flight cast.
        pPlayer->resetHp();
        pAlly->setHp( 320 );
        advance( 4500 );
        if( !pAlly->getCurrentAction() )
          return failed( __LINE__ );
        if( !defeat( { 2319770, 2319771, 2319772 } ) )
          return failed( __LINE__ );
        advance();
        if( pBattle->getState() != Event::Director::DutyInProgress )
          return failed( __LINE__ );
        if( !defeat( { 2319773 } ) )
          return failed( __LINE__ );
        advance();
        if( pAlly->getCurrentAction() )
          return failed( __LINE__ );
      }
    }
    else
    {
      if( !actor( 4089289 ) || !actor( 4089300 ) || actor( 4089289 )->hateListGetHighest() != actor( 4089300 ) ||
          actor( 3803263 ) || actor( 3854784 ) )
        return failed( __LINE__ );
      if( !wipe )
      {
        if( !defeat( { 4089296, 4089297, 4089298, 4089292, 4089293, 4089294 } ) )
          return failed( __LINE__ );
        advance();
        if( !actor( 3803263 ) || actor( 4089330 ) )
          return failed( __LINE__ );
        if( !defeat( { 3803263, 3803264, 4089325, 3803269, 3803267, 3803268 } ) )
          return failed( __LINE__ );
        advance();
        advance();
        if( actor( 4089330 ) )
          return failed( __LINE__ );
        advance( 3000 );
        if( !actor( 4089330 ) )
          return failed( __LINE__ );
      }
      actor( 4089289 )->setHp( 0 );
      advance();
      advance();
      if( !pPlayer->getEvent( director ) || !pBattle->getBNpcs().empty() || pBattle->getSequence() == 7 )
        return failed( __LINE__ );
      scene( 6 );
      advance( 30000 );
      pBattle->onUpdate( now );
      if( !pPlayer->hasCondition( Common::PlayerCondition::BetweenAreas ) || pPlayer->getEvent( director ) ||
          pBattle->getSequence() == 7 || !pBattle->getBNpcs().empty() )
        return failed( __LINE__ );

      auto pWarp = Common::Service< InstanceObjectCache >::ref().getPopRangeInfo( 3803262 );
      if( !pWarp )
        return failed( __LINE__ );
      Logger::info( "Quest transition to ({}, {}, {}) in territory {}", pWarp->m_pos.x, pWarp->m_pos.y,
                    pWarp->m_pos.z, pWarp->m_territoryTypeId );
      pPlayer->setConnected( true );
      auto& transferTasks = Common::Service< Manager::TaskMgr >::ref();
      transferTasks.update( Common::Util::getTimeMs() );
      transferTasks.update( Common::Util::getTimeMs() + 1100 );
      if( Common::Util::distance( pPlayer->getPos(), pWarp->m_pos ) > 0.1f ||
          !Common::Service< Manager::WarpMgr >::ref().finishWarp( *pPlayer ) )
        return failed( __LINE__ );
      pBattle->onUpdate( now + 100 );
      advance();
      if( pBattle->getSequence() != 7 || !actor( 4089338 ) || !actor( 3854784 ) || actor( 4018837 ) )
        return failed( __LINE__ );
      auto pGargoyle = actor( 4089338 );
      auto pMage = actor( 3854784 );
      if( pGargoyle->hateListGetHighest() != pPlayer || pMage->hateListGetHighest() )
        return failed( __LINE__ );

      // Either target can summon aid. Crossing the other threshold must
      // retain the same pair and must not complete the encounter early.
      auto pFirst = wipe ? pMage : pGargoyle;
      constexpr uint32_t threshold = 20;
      pFirst->setHp( pFirst->getMaxHp() * ( threshold + 2 ) / 100 );
      advance();
      advance();
      if( actor( 4018837 ) || actor( 4018839 ) )
        return failed( __LINE__ );
      pFirst->setHp( pFirst->getMaxHp() * threshold / 100 );
      advance();
      auto pYda = actor( 4018837 );
      auto pPapalymo = actor( 4018839 );
      if( !pYda || !pPapalymo || pYda->hateListGetHighest() != pMage || pPapalymo->hateListGetHighest() != pMage ||
          pMage->hateListGetHighest() != pYda )
        return failed( __LINE__ );
      if( wipe )
      {
        pPlayer->setHp( 0 );
        pBattle->onUpdate( now );
      }
      else
      {
        pGargoyle->setHp( 0 );
        pMage->setHp( pMage->getMaxHp() / 5 );
        advance();
        advance();
        if( actor( 4018837 ) != pYda || actor( 4018839 ) != pPapalymo ||
            pBattle->getState() != Event::Director::DutyInProgress )
          return failed( __LINE__ );
        pMage->setHp( 0 );
        advance();
      }
    }

    if( !wipe )
    {
      Logger::info( "{} checked {}/{} layouts, highest sampled attack {} against level {} with {} HP",
                    key, checked.size(), definition.participants.size(), maxHit, pTarget->getLevel(), targetHp );
      if( checked.size() != definition.participants.size() )
        return failed( __LINE__ );
    }
    if( support != definition.dutySupport.end() && pPlayer->hasStatusEffect( support->second.statusId ) )
      return failed( __LINE__ );
    if( battleId == 149 && ( pPlayer->hasStatusEffect( 908 ) || pPlayer->hasStatusEffect( 808 ) ) )
      return failed( __LINE__ );
    if( !validStats || quest.getSeq() != entry || !pBattle->getBNpcs().empty() )
      return failed( __LINE__ );
    if( wipe )
    {
      pBattle->onUpdate( now + 100 );
      if( pBattle->getState() != Event::Director::DutyFailed || pBattle->getSequence() != 0xfe )
        return failed( __LINE__ );
    }
    else
    {
      if( pBattle->getState() != Event::Director::DutyFinished || !pPlayer->getEvent( director ) )
        return failed( __LINE__ );
      // Check both rendered endings and dialogue scenes. The banner must
      // return first, and the quest must wait for the ending to finish.
      uint16_t ending = 0;
      switch( battleId )
      {
        case 15: ending = 9; break; // Spirithold Broken
        case 18: ending = 10; break; // Way Down in the Hole
        case 44: ending = 5; break; // Into a Copper Hell
        case 45: ending = 7; break; // Lord of the Inferno
        case 51: ending = 5; break; // Over the Rails
        case 71: ending = 10; break; // Five Easy Pieces
        case 85: ending = 13; break; // The Beast Within
        case 110: ending = 9; break; // Close Encounters of the VIth Kind
        case 146: ending = 5; break; // Our Answer
      }
      if( !pPlayer->getEvent( director )->acceptsReturn( 60001 ) )
        return failed( __LINE__ );
      if( ending || ( waves.empty() && !recordedIntro ) || classBattle || battleId == 16 || battleId == 107 || battleId == 114 || battleId == 134 )
        scene( 60001 );
      if( ending )
      {
        auto event = pPlayer->getEvent( director );
        if( !event || !event->acceptsReturn( ending ) || !event->isCutscene() || quest.getSeq() != entry )
          return failed( __LINE__ );
      }
      // Exercise the completion callback without queuing a world transfer for the test player.
      if( !pPlayer->getEvent( director ) || !scripts.onDutyComplete( *pBattle, *pPlayer ) || quest.getSeq() != ( expectedSequence ? expectedSequence : entry + 1 ) )
        return failed( __LINE__ );
      if( battleId == 110 && ( pPlayer->getPrevTerritoryTypeId() != 402 || pPlayer->getPrevPos().x > -170.f ) )
        return failed( __LINE__ );
      events.eventFinish( *pPlayer, director, 1 );
    }
    if( ( battleId == 18 || battleId == 61 || battleId == 71 ) && !wipe )
      pBattle->removeActor( pPlayer );
    else
      pBattle->onLeaveTerritory( *pPlayer );
    if( waves.empty() && !recordedIntro && !wipe && !grotto && !sultantree && !spirithold && !gladiator )
    {
      const uint16_t territory = copper ? 130 : inferno ? 146
                                                        : 148;
      auto pReturn = mgr.getTerritoryByTypeId( territory );
      if( !pReturn )
        return failed( __LINE__ );
      pPlayer->setTerritoryId( pReturn->getGuId() );
      pPlayer->setTerritoryTypeId( territory );
      if( shadows )
      {
        Common::Service< Manager::PlayerMgr >::ref().sendZoneInSetup( *pPlayer );
        if( pPlayer->getLevelSync() || pPlayer->getEffectiveLevel() != 20 )
          return failed( __LINE__ );
      }
      if( inferno )
      {
        auto& cache = Common::Service< InstanceObjectCache >::ref();
        auto talk = [ & ]( uint16_t type, uint32_t npcId, uint16_t scene ) {
          auto pZone = mgr.getTerritoryByTypeId( type );
          auto pNpcs = cache.getAllENpc( type );
          if( !pNpcs || !pZone )
            return failed( __LINE__ );
          auto npc = std::find_if( pNpcs->begin(), pNpcs->end(), [ & ]( const auto& entry ) {
            return events.getActorBaseId( entry.first ) == npcId;
          } );
          if( npc == pNpcs->end() )
            return failed( __LINE__ );
          pPlayer->setTerritoryId( pZone->getGuId() );
          pPlayer->setTerritoryTypeId( type );
          events.eventStart( *pPlayer, npc->first, questId, Event::EventHandler::Talk, 0, 0 );
          if( !scripts.onTalk( *pPlayer, npc->first, questId ) )
            return failed( __LINE__ );
          auto pEvent = pPlayer->getEvent( questId );
          if( !pEvent || !pEvent->hasPlayedScene() )
            return failed( __LINE__ );
          events.handleReturnEventScene( *pPlayer, questId, scene, 0, 1, { 0 } );
          return true;
        };
        if( pPlayer->getPrevTerritoryId() != pReturn->getGuId() || !talk( 146, 1005017, 14 ) )
          return failed( __LINE__ );
        auto& progress = pPlayer->getDutyProgress();
        if( quest.getSeq() != 4 || !progress.isUnlocked( 20001 ) || !progress.complete( *pPlayer, 20001 ) ||
            quest.getSeq() != 5 || !progress.isCleared( 20001 ) )
          return failed( __LINE__ );
        if( pPlayer->getPrevTerritoryTypeId() != 145 || !talk( 145, 1005156, 40 ) || quest.getSeq() != 255 )
          return failed( __LINE__ );
        pPlayer->updatePrevTerritory();
        const auto previous = pPlayer->getPrevPos();
        if( progress.complete( *pPlayer, 20001 ) || Common::Util::distance( previous, pPlayer->getPrevPos() ) > 0.f )
          return failed( __LINE__ );
        auto pWesternThanalan = mgr.getTerritoryByTypeId( 140 );
        if( !pWesternThanalan )
          return failed( __LINE__ );
        pPlayer->setTerritoryId( pWesternThanalan->getGuId() );
        pPlayer->setTerritoryTypeId( 140 );
        constexpr uint32_t entrance = 4148333;
        constexpr uint32_t warp = 131088;
        events.eventStart( *pPlayer, entrance, warp, Event::EventHandler::Talk, 0, 0 );
        if( !scripts.onTalk( *pPlayer, entrance, warp ) )
          return failed( __LINE__ );
        events.handleReturnEventScene( *pPlayer, warp, 0, 0, 1, { 1 } );
        if( !talk( 212, 1005012, 51 ) || quest.getSeq() != 255 )
          return failed( __LINE__ );
      }
      else if( leia )
      {
        events.eventStart( *pPlayer, 3857282, questId, Event::EventHandler::Talk, 0, 0 );
        scripts.onTalk( *pPlayer, 3857282, questId );
        events.handleReturnEventScene( *pPlayer, questId, 11, 0, 0, {} );
        if( quest.getSeq() != 5 || quest.getUI8BH() != 1 )
          return failed( __LINE__ );
      }
      else
      {
        events.eventStart( *pPlayer, pPlayer->getId(), questId, Event::EventHandler::EnterTerritory, 0, territory );
        scripts.onEnterTerritory( *pPlayer, questId, 0, 0 );
        events.handleReturnEventScene( *pPlayer, questId, shadows ? 5 : copper ? 12 : 20, 0, 0, {} );
        if( quest.getSeq() != ( shadows ? 3 : 255 ) )
          return failed( __LINE__ );
      }
    }
    Logger::info( "Quest battle {} timeline {} passed", battleId, wipe ? "failure" : "retry and completion" );
    if( !pBattle->getEncounters().empty() || pBattle->getPlayerPtr() )
      return false;
    if( !wipe )
      recordCoverage( questId, Coverage::Timeline );
    // The test clock never runs the world's idle-instance collector. Release
    // each completed territory and its navigation mesh before the next case.
    return mgr.removeTerritoryInstance( pBattle->getGuId() );
  }

  bool testQuestBattles()
  {
    struct Battle
    {
      uint32_t quest;
      uint16_t id;
      const char* key;
      uint8_t sequence;
    };
    constexpr Battle battles[] = {
      { 65981, 11, "ChasingShadows", 1 },
      { 65983, 12, "ToGuardaGuardian", 2 },
      { 65697, 14, "LeiasLegacy", 3 },
      { 65665, 15, "SpiritholdBroken", 3 },
      { 65797, 19, "UldahsMostWanted", 4 },
      { 65824, 19, "UldahsMostWanted", 4 },
      { 66079, 35, "LurkersintheGrotto", 1 },
      { 66086, 37, "UnderneaththeSultantree", 1 },
      { 66196, 44, "IntoaCopperHell", 4 },
      { 65879, 45, "LordoftheInferno", 2 }
    };
    for( const auto& battle : battles )
    {
      if( !testQuestBattle( battle.quest, battle.id, battle.key, battle.sequence, true ) ||
          !testQuestBattle( battle.quest, battle.id, battle.key, battle.sequence, false ) )
        return false;
      if( battle.id == 45 && !testQuestBattle( battle.quest, battle.id, battle.key, battle.sequence, false, true ) )
        return false;
    }
    struct ClassBattle
    {
      uint32_t quest;
      uint16_t id;
      const char* key;
      uint8_t sequence;
      uint8_t next;
      std::vector< std::vector< uint32_t > > waves;
    };
    const ClassBattle training[] = {
      { 66590, 67, "HowtoQuitYou", 1, 2, { { 4272556, 4272557, 4272558, 4272559 }, { 4272579, 4272580, 4272581 }, { 4273323, 4273324, 4273327 }, { 4273307 } } },
      { 66596, 69, "KeepingtheOath", 2, 255, { { 4293477, 4293479 }, { 4293524, 4293525, 4293526 }, { 4293547, 4293548, 4293553 }, { 4293997, 4293999 } } },
      { 66602, 71, "FiveEasyPieces", 1, 255, { { 4268991, 4268992 }, { 4268993, 4268994 }, { 4268988 } } },
      { 66608, 72, "IntotheDragonsMaw", 1, 255, { { 4287079, 4287082 }, { 4287083 }, { 4287051 } } },
      { 66626, 78, "RequiemfortheFallen", 1, 255, { { 4288585, 4288586, 4288587 }, { 4288588, 4288589 }, { 4288556, 4288557 }, { 4288595, 4288596 }, { 4288578 } } },
      { 67640, 149, "ICouldHaveTrancedAllNight", 3, 255, { { 5919032, 5919042, 5919041 }, { 5919046, 5919047, 5919048 } } },
      { 67641, 148, "AFlarefortheDramatic", 1, 2, { { 5907985, 5907986, 5907987, 5907984 } } },
      { 66632, 82, "PrimalBurdens", 3, 4, { { 4302960, 4302979, 4328234 } } },
      { 66638, 85, "TheBeastWithin", 1, 2, { { 4305708, 4305709, 4305715 }, { 4305752, 4305753, 4305761 }, { 4305764, 4305765, 4305766 }, { 4305771, 4305772, 4305777 } } },
      { 65770, 100, "MasterandStudent", 5, 255, { { 5112969, 5112977 }, { 5112962, 5112979, 5112980 }, { 5032404 } } },
      { 66595, 68, "ParleyintheSagolii", 1, 255, { { 4296942, 4296943 }, { 4296944, 4296945 }, { 4296937 } } },
      { 66624, 77, "DoingIttheBardWay", 1, 255, { { 4298953, 4298954 }, { 4298957, 4298958 }, { 4298952 } } },
      { 66631, 81, "AusteritiesofWind", 1, 2, { { 4321859, 4321860, 4302452, 4302454, 4302455, 4302448 } } },
      { 65769, 99, "TheCrowKnows", 3, 255, { { 5143464, 5143473 }, { 5143522, 5143526 }, { 5143463 } } },
      { 66540, 63, "FoolMeTwice", 2, 255, { { 4270002, 4270007, 4270011 }, { 4270059, 4270060, 4270061 }, { 4270036 } } },
      { 66541, 64, "EveryLittleThingSheDoesIsMagitek", 10, 255, { { 4277127, 4277134 }, { 4277135, 4277136 } } },
      { 66057, 65, "EscapefromCastrumCentri", 5, 6, { { 4278232, 4278234, 4278235 }, { 4278298, 4278300, 4278305 }, { 4278529, 4278538, 4278558 }, { 4285260, 4285261 }, { 4287242, 4287243 } } },
      { 66635, 84, "TheConsequencesofAnger", 1, 2, { { 4303610, 4303613, 4303619 }, { 4303623, 4303627 }, { 4303542 } } },
      { 65753, 98, "NinjaBathin", 5, 255, { { 5126289, 5126291, 5126327 }, { 5126369, 5126370 }, { 5126373 } } },
      { 66519, 62, "NotoriousBiggs", 2, 255, { { 4264130, 4264135, 4264138, 4264140 }, { 4264377, 4264378, 4264380 }, { 4264403, 4264404, 4264406 } } },
      { 66628, 80, "AusteritiesofEarth", 1, 2, { { 4301671, 4301672, 4301673, 4301681, 4301682, 4301700 }, { 4301698, 4301699 } } },
      { 65751, 97, "OnceUponaTimeinDoma", 5, 6, { { 5045545 }, { 5045698, 5045699 }, { 5045717 } } },
      { 66448, 60, "IntheEyesofGodsandMen", 3, 255, { { 4261259, 4261275, 4261276 }, { 4261302, 4261303 }, { 4261305 } } },
      { 66477, 61, "TheHereticamongUs", 1, 255, { { 4256791, 4256796 }, { 4256804, 4256805 }, { 4291248 } } },
      { 66503, 86, "HistoryRepeating", 3, 4, { { 4294343, 4294345, 4294347 }, { 4294439, 4294440, 4294441 }, { 4294750, 4294751 }, { 4294755, 4294756, 4294758 }, { 4294766 } } },
      { 65662, 90, "StrayintotheShadows", 6, 7, { { 5032415 }, { 5032416, 5032417 }, { 5032445, 5032447 } } },
      { 65680, 91, "StifledScreams", 5, 255, { { 5041156, 5041169 }, { 5041160, 5041168 }, { 5041172, 5041171 } } },
      { 65681, 92, "SlavetotheCode", 1, 255, { { 5039760, 5039758 }, { 5039769, 5039767 }, { 5039765, 5039764 } } },
      { 65682, 93, "GrinnersintheMist", 7, 8, { { 5042744, 5045558 }, { 5045543, 5045559 }, { 5045696 }, { 5045697, 5045705 } } },
      { 65684, 94, "SweetSorrows", 5, 6, { { 5047099, 5047100 }, { 5047777, 5047778 }, { 5047781, 5047780 } } },
      { 65691, 95, "CloyingVictory", 1, 255, { { 5072084, 5072088 }, { 5072110, 5072115 }, { 5072762, 5072763, 5072764 }, { 5072146, 5072145 } } },
      { 65749, 96, "MyFirstMudra", 3, 255, { { 5032996, 5032997 }, { 5033011 }, { 5033008, 5033009 }, { 5032995 } } },
      { 66612, 73, "TheVoidgateBreathesGloomy", 1, 2, { { 4294980, 4294986, 4294988 }, { 4294992, 4294997, 4294998 }, { 4294984, 4294987, 4294989, 4294990 } } },
      { 66614, 74, "AlwaysBetonBlack", 2, 3, { { 4278142, 4278143, 4278336, 4278337 }, { 4278156, 4278157 }, { 4278139 } } },
      { 66992, 89, "GuardianofEorzea", 2, 255, { { 4755440 }, { 4755441 } } },
      { 65624, 101, "TheReasonRoaille", 3, 255, { { 5068287, 5068288, 5068290, 5068291 }, { 5069486, 5069487, 5069490, 5069491 }, { 5068286, 5068285 } } },
      { 67124, 111, "AttheEndofOurHope", 1, 2, { { 5888456, 5888460 }, { 5888461, 5888462 }, { 5888463, 5888464 }, { 5888465, 5888466 } } },
      { 67131, 104, "ASeriesofUnfortunateEvents", 3, 4, { { 5886181, 5886182 }, { 5886191, 5886193, 5886194 }, { 5886200, 5886201 } } },
      { 67133, 105, "DivineIntervention", 3, 255, { { 5853420, 5853421 } } },
      { 67137, 106, "KeepingtheFlameAlive", 1, 2, { { 5855179, 5855184 }, { 5855190, 5855192 }, { 5856054, 5856055, 5856053 } } },
      { 67142, 108, "SoundingOuttheAmphitheatre", 1, 2, { { 5855123, 5855522, 5855524, 5855525 }, { 5855542, 5855541, 5855544, 5855543 }, { 5855643, 5855644, 5855648, 5855647 } } },
      { 65856, 18, "WayDownintheHole", 4, 6, { { 3872242 } } },
      { 65798, 20, "ThatOldFamiliarFeeling", 4, 255, { { 3993614, 3993615, 3993616, 3993617, 3993618 }, { 3993218, 3993219, 3993220, 3993221, 3993222, 3993250, 3993251 }, { 3993388, 3993389, 3993390, 3993391, 3993392, 3993399, 3993528, 3993529, 3993544 } } },
      { 65799, 21, "TheFaceofThal", 6, 255, { { 4001017, 4001018, 4001019, 4001020, 4001025, 4001026, 4001073, 4001028, 4001029 }, { 4001081, 4001082, 4001083, 4001084, 4001089, 4001091, 4001229, 4001094, 4001095 }, { 4001104, 4001105, 4001106, 4001107, 4001113, 4001116, 4001118, 4001144 } } },
      { 65800, 22, "OnHolyGround", 5, 255, { { 4004494, 4004495, 4004491 } } },
      { 65801, 23, "TheRematch", 4, 255, { { 4011007, 4011008 }, { 4011009, 4011010 }, { 4011011, 4011012 }, { 4011014, 4011015 }, { 4011122 }, { 4011419, 4011422, 4011426, 4011434, 4011442 } } },
      { 65950, 24, "VictoryinPeril", 4, 255, { { 3970651, 3970655, 3970671, 3970673 }, { 3970684, 3970685, 3970686, 3970675, 4103658 } } },
      { 65849, 25, "AxeintheStone", 10, 255, { { 4107370, 4107372, 4107432 }, { 4107418, 4107419, 4107420, 4107433 }, { 4107421, 4107422, 4107423, 4107434, 4107435 }, { 4107424, 4107425, 4107426, 4107427, 4107428, 4107436, 4107437 } } },
      { 65853, 26, "TheMountainthatStrides", 6, 7, { { 4125273, 4125274, 4125275, 4125276, 4125277, 4125280 }, { 4125319, 4125320, 4125312, 4125316, 4125321, 4125317 }, { 4125338, 4125340, 4125342, 4125343, 4125345 } } },
      { 65854, 27, "BleederofthePack", 2, 255, { { 4126546, 4126547, 4126548, 4126549, 4126550, 4126551 }, { 4126569, 4126570, 4126571, 4126573, 4126574, 4126575 }, { 4126627, 4126628, 4126629, 4126631, 4126632, 4126633 }, { 4126649, 4126655, 4126656, 4126657, 4126658 }, { 4126659 } } },
      { 65855, 28, "BringingDowntheMountain", 7, 255, { { 4127477, 4127478, 4127479, 4127480, 4127481, 4127482 }, { 4127485, 4127486, 4127487, 4127488, 4127489, 4127490 }, { 4127491, 4127492, 4127493, 4127494, 4127495, 4127496 }, { 4127476 } } },
      { 66005, 29, "JustDeserts", 4, 6, { { 4082418 } } },
      { 66094, 30, "TheSpiritIsWilling", 5, 6, { { 4081077, 4081078, 4081080, 4081081 }, { 4081099, 4081100, 4081102, 4081103, 4081104, 4081105 }, { 4081113, 4081114, 4081115, 4081116, 4081117 } } },
      { 66098, 31, "KeepingtheSpiritAlive", 4, 255, { { 4074121, 4074122, 4074123 } } },
      { 66102, 32, "StarcrossedRivals", 4, 255, { { 4082315, 4082316, 4082317 }, { 4082311, 4082312, 4082314 }, { 4082323 }, { 4082299 } } },
      { 66103, 33, "ReturnoftheHolyfistTrial", 3, 4, { { 4075236, 4075238, 4075239 } } },
      { 66103, 34, "ReturnoftheHolyfist", 4, 255, { { 4082379, 4082380, 4082383, 4082384, 4082385, 4082392, 4082393, 4082394 }, { 4082402, 4082403, 4082399, 4082400, 4082401, 4082404 }, { 4163992, 4163993 }, { 4082372 } } },
      { 66080, 36, "FeintandStrike", 2, 255, { { 4102992, 4102993, 4102994, 4102999, 4103000, 4103001 }, { 4103170, 4103171, 4103160, 4103161, 4103168, 4103169 }, { 4102991, 4103180 }, { 4103186, 4103187 } } },
      { 66087, 38, "DutyHonorCountry", 2, 255, { { 4087440, 4087443, 4087445, 4087449, 4087451, 4087452 }, { 4087493, 4087494, 4087498, 4087499, 4087502, 4087504 }, { 4087437, 4087563 }, { 4087572, 4087573 } } },
      { 65872, 39, "OhCaptainMyCaptain", 1, 255, { { 4093955, 4093957, 4093961, 4093962 } } },
      { 65886, 40, "TheThreatofSuperiority", 4, 255, { { 4033627, 4033629, 4033631 }, { 4033691, 4033692 }, { 4089803, 4089804, 4089805 }, { 4169221 } } },
      { 65887, 41, "TheThreatofPerplexity", 7, 8, { { 4031432, 4031434, 4031747 } } },
      { 65888, 42, "TheHiddenChapter", 5, 255, { { 4035753, 4035757, 4035758 }, { 4035762, 4035763, 4035764 }, { 4035765 } } },
      { 65889, 43, "FacingYourDemons", 5, 255, { { 4031416, 4031423, 4031424 }, { 4031425 } } },
      { 65992, 50, "TacticalPlanning", 4, 5, { { 4255772, 4255773, 4255774 }, { 4255781, 4255782, 4255783 }, { 4255787, 4255785, 4255786 } } },
      { 65993, 50, "TacticalPlanning", 4, 5, { { 4255772, 4255773, 4255774 }, { 4255781, 4255782, 4255783 }, { 4255787, 4255785, 4255786 } } },
      { 65994, 51, "OvertheRails", 4, 255, { { 4256144, 4256145, 4256146 }, { 4256162, 4256163, 4256164, 4256167, 4256170, 4256171, 4256187, 4256188 }, { 4256182, 4256183, 4256184 }, { 4256194, 4256195 }, { 4256168 } } },
      { 65995, 52, "PincerManeuver", 6, 255, { { 4256750, 4256751, 4256758, 4256759, 4256760, 4256776, 4256777 }, { 4256753, 4256754, 4256755, 4256761, 4256762, 4256763, 4256782, 4256783 }, { 4256766, 4256772 }, { 4256788, 4304848 }, { 4256789 } } },
      { 65997, 53, "SinkingDoesmaga", 7, 8, { { 4256381, 4256382, 4256711, 4256712, 4256718 }, { 4256383 }, { 4256530, 4256531, 4256707, 4256708 }, { 4256706, 4256717 }, { 4256719 }, { 4256387, 4256540, 4256716 } } },
      { 66585, 66, "PrideandDutyWillTakeYoufromtheMountain", 2, 3, { { 4299990, 4299991, 4299992 }, { 4299995, 4299997, 4299999, 4300001, 4300006, 4300007 }, { 4300009, 4300010, 4300011, 4300012, 4300013 }, { 4300014, 4300015, 4300016, 4300017, 4300018, 4300121, 4300122, 4300123 } } },
      { 66597, 70, "BrotherfromAnotherMother", 3, 255, { { 4306246, 4306247, 4306248, 4306249, 4306250, 4306251 }, { 4306253 }, { 4306259, 4306260, 4306261 } } },
      { 66627, 79, "AusteritiesofFlame", 2, 3, { { 4300454, 4300455, 4300456, 4300459, 4300461, 4300462, 4300450 } } },
      { 66633, 83, "ForgottenbutNotGone", 2, 3, { { 4304111, 4304112, 4304113 }, { 4304114, 4304115, 4304116 }, { 4304117, 4304118, 4304119 } } },
      { 66276, 13, "NouveauRiche", 6, 255, { { 4293092, 4293093, 4293095 }, { 4293110, 4293109, 4293111 }, { 4293099, 4293096 } } },
      { 66216, 46, "TheCompanyYouKeepTwinAdder", 2, 255, { { 4103779, 4103793 }, { 4103781, 4103782 }, { 4103777, 4103775 }, { 4103788 } } },
      { 66218, 47, "TheCompanyYouKeepImmortalFlames", 2, 255, { { 4105373, 4105375 }, { 4105371, 4105372 }, { 4105370, 4105369 }, { 4105368 } } },
      { 66217, 48, "TheCompanyYouKeepMaelstrom", 2, 255, { { 4105805, 4105804 }, { 4105807, 4105806 }, { 4105803, 4105802 }, { 4105862 } } },
      { 66260, 57, "BrotherlyLove", 3, 255, { { 4255869, 4255870 }, { 4255896, 4255897 }, { 4255903 }, { 4255868 } } },
      { 66318, 58, "BigTroubleinLittleAlaMhigo", 3, 255, { { 4252772, 4252773 }, { 4252775, 4252776 }, { 4252785 }, { 4252035 } } },
      { 66347, 59, "TheLominsanWay", 1, 255, { { 4295472 }, { 4295473 }, { 4295470 } } },
      { 65612, 2, "CoeurlclawFalconers", 1, 2, { { 3708966, 3715772 }, { 3762271 } } },
      { 65612, 3, "TheOnethatGotAway", 2, 255, { { 3762259, 3762262 }, { 3762267 } } },
      { 65607, 4, "Homecoming", 4, 255, { { 3906824, 3906825 }, { 3777844 } } },
      { 65606, 5, "ToCatchaPoacher", 4, 5, { { 3818973, 3818974 }, { 3818975 } } },
      { 65604, 6, "ViolatorsWillBeShot", 4, 5, { { 3818957, 3818959 }, { 3818956 } } },
      { 65591, 7, "ADangerousProposition", 4, 255, { { 3792905, 3792907 }, { 3792908, 3792909 }, { 3792898 } } },
      { 65592, 8, "LancersTrial", 1, 2, { { 3793627 }, { 3793628 }, { 3793632 } } },
      { 65975, 9, "RescueThibain", 1, 2, { { 3818776, 3818777 }, { 3818778, 3818779 } } },
      { 65975, 10, "ProofofMight", 2, 255, { { 4312452, 4312453 }, { 3818846 } } },
      { 65628, 16, "TrialbyWater", 6, 7, { { 3905947, 3879109, 3875540 }, { 4263967, 4263918, 4263917, 3905948 },
                                            { 4263970, 4263936, 4263935, 4263934, 4263969 } } },
      { 66620, 76, "HeartoftheForest", 1, 255, { { 4290111, 4290109, 4290106, 4290095, 4290094, 4290093 },
          { 4292767, 4292766, 4292765 }, { 4292908, 4292907, 4292906 }, { 4290120, 4290117, 4290128, 4290126 } } },
      { 67180, 107, "FamiliarFaces", 2, 255, {} },
      { 67175, 109, "FireandBlood", 4, 255, {} },
      { 67193, 112, "AnIlluminatiIncident", 1, 2, {} },
      { 67218, 114, "DestructionintheNameofJustice", 5, 255, {} },
      { 67256, 115, "AJourneyofPurification", 2, 3, {} },
      { 67261, 134, "HandsofHealing", 4, 5, {} },
      { 65977, 17, "InNaturesEmbrace", 7, 255, {} },
      { 65627, 54, "WindTrial", 4, 5, {} },
      { 65592, 55, "LanceofDestiny", 5, 255, { { 4248928, 4248929 }, { 4248927 } } },
      { 65976, 56, "LikeMotherLikeDaughter", 3, 4, {} },
      { 66615, 75, "SeerFolly", 1, 255, {} },
      { 66137, 103, "AndMyAxe", 4, 255,
        { { 5821959, 5821960, 5821963, 5821964, 5821966, 5821967, 5821968, 5821971, 5821973, 5821976 },
          { 5822009, 5822010, 5822012, 5822013, 5822014 },
          { 5822020, 5822030 } } },
      { 67212, 135, "ForwardtheRoyalMarines", 3, 4,
        { { 0, 1 },
          { 5888477, 5888478, 5888482, 5888486 },
          { 0, 2 },
          { 0, 3 },
          { 5888488, 5888489, 5888490, 5888498 },
          { 0, 4 },
          { 1, 5887404, 68 },
          { 5887404, 5888500, 5888501, 5888502 } } },
      { 67203, 110, "CloseEncountersoftheVIthKind", 3, 255,
        { { 1, 5872306, 72 },
          { 5872306, 5872308, 5872309, 5872310, 5872311, 5891587, 5891588 } } },
      { 67219, 126, "TheDefiantOnes", 1, 2,
        { { 5891375, 5891376, 5891377 },
          { 5891410, 5891412, 5891413 },
          { 5891418, 5891419, 5891420 },
          { 1, 5891463, 69 },
          { 5891463, 5891473, 5891474, 5891475, 5891476, 5891478, 5891479 } } },
      { 67208, 113, "Quarantine", 1, 2,
        { { 5874601 } } },
      { 66122, 102, "DutyandtheBeast", 1, 255,
        { { 5867394 } } },
      { 67228, 116, "SwornUponaLance", 2, 3,
        { { 5877448, 5877449, 5877451 },
          { 5877656, 5877657, 5877659, 5877661, 5877662, 5877663, 5877706 },
          { 5877762, 5877763, 5877765, 5877766, 5877769 } } },
      { 67238, 117, "BloodontheSands", 4, 255,
        { { 5868003, 5868005, 5868006, 5868007, 5868008 },
          { 5868009, 5868010, 5868011, 5868012, 5868013, 5868014 },
          { 5868015, 5868018, 5868019, 5868020, 5868022, 5868023, 5868024, 5868025, 5868026 },
          { 5868028 } } },
      { 67243, 118, "AJoyefulReunion", 4, 5,
        { { 5873790, 5873791, 5873792, 5873793, 5873794, 5873795, 5873798, 5873799 },
          { 5873802 } } },
      { 67549, 143, "FortuneFavorstheBole", 1, 255,
        { { 5898639, 5898640, 5898644 },
          { 0, 1 },
          { 5898699, 5898704, 5898705 },
          { 0, 2 },
          { 5898690, 5898691, 5898692, 5898693 },
          { 0, 3 },
          { 5898710, 5898711, 5898712, 5898713 },
          { 0, 4 },
          { 5898717, 5898718, 5898719 },
          { 0, 5 },
          { 5898722, 5898724, 5898725 },
          { 5898739, 5898740 },
          { 0, 6 } } },
      { 67552, 144, "SlingsandArrows", 5, 255,
        { { 5901667, 5901686, 5901687 },
          { 0, 1 },
          { 1, 5901694, 60 },
          { 5901694, 5901711, 5901712, 5901713, 5901734, 5901735, 5901733, 5901737, 5901738, 5901740 } } },
      { 67555, 119, "SpearheadingInitiatives", 2, 3,
        { { 5877179, 5881577, 5881580, 5881581, 5881582, 5881583, 5881584, 5881585, 5881586, 5881640, 5883762 },
          { 5881763, 5881764, 5883269, 5883270, 5883276, 5883279 },
          { 5883726, 5883752, 5883754, 5883756, 5883758, 5883760, 5885849 },
          { 0, 1 } } },
      { 67561, 141, "TheHandsofFate", 3, 4,
        { { 1, 5890136, 78 },
          { 1, 5890136, 45 },
          { 5890136, 5890137, 5890138, 5890139, 5890402, 5890403, 5890404, 5890405, 5890146, 5890148, 5890149, 5890150, 5890152, 5890153 } } },
      { 67231, 142, "DragoonsFate", 4, 255,
        { { 1, 5896375, 60 },
          { 5896375, 5896559, 5896825, 5896826, 5896827, 5896828, 5896829, 5896830, 5896831 } } },
      { 67553, 120, "EwerRight", 3, 4,
        { { 5885437, 5885438, 5885439, 5885457, 5885458 },
          { 5885456, 5890367 } } },
      { 67559, 121, "FeatherintheCap", 4, 255,
        { { 5886121, 5886122, 5886123 },
          { 5886146, 5886147, 5886148, 5886149, 5886150, 5886151, 5886152, 5886153, 5890660 } } },
      { 67252, 122, "WhenGnathsCry", 1, 2,
        { { 5886225, 5886227, 5886228, 5960883, 5960884 },
          { 0, 1 },
          { 5886234, 5886235, 5886236, 5924207 } } },
      { 67564, 123, "AgainsttheShadow", 1, 2,
        { { 1, 5886249, 70 },
          { 5886249, 5886250, 5887413, 5916107 } } },
      { 67221, 124, "NinjaAssassin", 6, 7,
        { { 5886267, 5886268 },
          { 1, 5886266, 60 },
          { 5886266, 5887414, 5887415 } } },
      { 67233, 127, "MasterofMarksmanship", 1, 255,
        { { 5895626, 5895627, 5895628, 5895629, 5895630, 5895631, 5895632 },
          { 5895642, 5895646, 5895648 },
          { 5895752, 5895753, 5895755, 5895756 },
          { 5895760 } } },
      { 67236, 128, "SecuringtheLocks", 5, 6,
        { { 5901132, 5901135, 5901136 },
          { 5901137, 5901138, 5901139 },
          { 5901140, 5901141, 5901142 },
          { 5901143, 5901144, 5901145, 5901146, 5901147 },
          { 5901148, 5901149, 5901150, 5901151 },
          { 5901154, 5901155 },
          { 5901159, 5901160, 5901161, 5901162, 5901163 },
          { 5901165 } } },
      { 67240, 129, "ThePowerofaTourney", 2, 3,
        { { 0, 1 },
          { 0, 2 },
          { 0, 3 },
          { 0, 4 },
          { 5888345, 5889773, 5889774, 5889775, 5889776, 5889777, 5889778, 5889779, 5889780, 5889781, 5889782, 5889783, 5889944, 5889945, 5889946, 5889947, 5890333, 5890338, 5890339 } } },
      { 67248, 130, "RiseoftheMachinists", 3, 255,
        { { 5905396, 5905397, 5905398, 5905399 },
          { 5905402, 5905403, 5905404 },
          { 5905414, 5905415, 5905417 },
          { 5905420, 5905421, 5905422 },
          { 5905655 },
          { 5905657, 5905658, 5905659 },
          { 5905661, 5905662, 5905663 },
          { 5905667, 5905670, 5905672 } } },
      { 67224, 131, "InHerDefense", 5, 6,
        { { 5907872, 5907873, 5907874 },
          { 5907875, 5907876, 5907877 },
          { 5907878, 5907879, 5907880 },
          { 5907870, 5907882 },
          { 5907883, 5907884, 5907885 },
          { 5907887, 5907888, 5907889 },
          { 5907866 } } },
      { 67567, 132, "AppetiteforDestruction", 2, 255,
        { { 1, 5908804, 80 },
          { 1, 5908804, 45 },
          { 5908804, 5908820, 5908821, 5908822, 5908823, 5908838, 5908840 },
          { 1, 5908852, 60 },
          { 5908852, 5908854, 5908856, 5908857, 5908858, 5908860, 5908861 } } },
      { 67254, 133, "TheBalladofOblivion", 3, 4,
        { { 5908651 } } },
      { 67573, 125, "ThisLittleSwordofMine", 5, 6,
        { { 5882353 },
          { 1, 5886099, 60 },
          { 5886099, 5886100, 5886101, 5886102 } } },
      { 67592, 136, "HeroicReprise", 5, 6,
        { { 5892007, 5892008, 5892010, 5892011, 5892012, 5892013, 5892014, 5892015 },
          { 0, 1 },
          { 5892058, 5892059, 5892060, 5892062, 5892063, 5892064, 5892065, 5892066, 5892067 },
          { 5892079, 5892080, 5892085 } } },
      { 67593, 137, "DeclarationofBlood", 2, 3,
        { { 5892107, 5892108, 5892109, 5892110, 5892111, 5892113, 5892115, 5892116, 5892118, 5892119, 5892121 },
          { 5892101 },
          { 0, 1 } } },
      { 67597, 138, "KindredSpirits", 2, 3,
        { { 5892164, 5892165 }, { 5892168, 5892169, 5892170 }, { 5892174, 5892175, 5892176, 5892177 }, { 5892178, 5892180, 5892181 } } },
      { 67600, 139, "Absolution", 2, 255,
        { { 5892197, 5892198, 5892199, 5892200, 5892201, 5892202 },
          { 5892203, 5892204, 5892205, 5892206 },
          { 5892207, 5892208, 5892209, 5892210, 5892211, 5892212 },
          { 5892213, 5892214, 5892215, 5892216, 5892217, 5892218, 5892219, 5892220, 5892221, 5892222, 5892223, 5892224, 5892225 },
          { 5892196 } } },
      { 67570, 140, "BigSolleretstoFill", 7, 8,
        { { 5891816, 5891818, 5891819, 5891820 },
          { 5891821, 5891822, 5891823, 5891824, 5891825, 5891826 } } },
      { 67590, 145, "IshgardianJustice", 4, 5,
        { { 5909971, 5909972, 5909973 },
          { 5909990, 5909992, 5909993, 5909994 },
          { 5910062, 5910063, 5910064, 5910065 },
          { 5910079, 5910080, 5910081 },
          { 5910093, 5910094 },
          { 0, 1 } } },
      { 67594, 146, "OurAnswer", 5, 255,
        { { 1, 5911855, 60 },
          { 5911855, 5911861, 5911862, 5911864, 5911865, 5911866, 5911867, 5911868, 5911869 } } },
      { 67599, 147, "TheFlameintheAbyss", 5, 6,
        { { 5912556, 5912557 },
          { 5912558, 5912559 },
          { 5912560, 5912561, 5912562 } } },
      { 67699, 150, "AsGoesLightSoGoesDarkness", 1, 2,
        { { 6149344, 6153943, 6153944, 6160873, 6160890 },
          { 6160879, 6160880, 6160891 },
          { 0, 1 },
          { 6149347, 6153938, 6153939, 6160888, 6160889 },
          { 6153934, 6153935, 6160942, 6160943 },
          { 6153951, 6160894 },
          { 6149349, 6160908, 6160909 },
          { 0, 2 },
          { 6153807, 6153826 },
          { 6160944, 6160945, 6160949 },
          { 6149353, 6163963, 6163964, 6163965, 6163967 } } },
    };
    for( const auto& battle : training )
    {
      if( battle.id == 103 &&
          !testQuestBattle( battle.quest, battle.id, battle.key, battle.sequence, true, false, battle.next, battle.waves, true ) )
        return false;
      if( ( battle.id == 149 || battle.id == 82 || battle.id == 135 || battle.id == 141 || battle.id == 132 ) &&
          !testQuestBattle( battle.quest, battle.id, battle.key, battle.sequence, false, false, battle.next, battle.waves, true ) )
        return false;
      for( bool wipe : { true, false } )
      {
        if( !testQuestBattle( battle.quest, battle.id, battle.key, battle.sequence, wipe, false,
                              battle.next, battle.waves ) )
          return false;
      }
    }
    return true;
  }

  static bool testLeveJournal()
  {
    LeveJournal journal;
    constexpr auto period = LeveJournal::Period;
    if( journal.allowances || !journal.refresh( 10 * period + 37 ) || journal.allowances != 3 ||
        journal.refresh( 11 * period - 1 ) || !journal.refresh( 12 * period ) || journal.allowances != 9 )
      return false;
    journal.refresh( 90 * period );
    journal.refresh( 92 * period );
    if( journal.allowances != 100 || journal.lastRefresh != 92 * period )
      return false;
    --journal.allowances;
    if( journal.refresh( 92 * period + 1 ) || journal.refresh( 91 * period ) || journal.allowances != 99 )
      return false;

    journal.slots[ 0 ] = { 546, LeveEntry::Complete };
    journal.slots[ 1 ] = { 537, LeveEntry::Active };
    journal.slots[ 2 ] = { 538, LeveEntry::Accepted };
    journal.slots[ 3 ] = journal.slots[ 2 ];
    journal.markComplete( 546 );
    const auto bytes = journal.saveSlots();
    if( bytes.size() != 160 || bytes[ 0 ] != 0x22 || bytes[ 1 ] != 2 || bytes[ 2 ] != 255 ||
        journal.completed.size() != 200 || journal.completed[ 68 ] != 0x20 )
      return false;
    LeveJournal loaded;
    loaded.load( bytes, { journal.completed.begin(), journal.completed.end() }, journal.lastRefresh, journal.allowances );
    return loaded.slots[ 0 ].sequence == LeveEntry::Complete && loaded.slots[ 1 ].sequence == LeveEntry::Failed &&
           loaded.slots[ 2 ].sequence == LeveEntry::Accepted && !loaded.slots[ 3 ].id &&
           loaded.hasCompleted( 546 ) && !loaded.hasCompleted( 537 ) && loaded.allowances == 99 &&
           loaded.refresh( 93 * period ) && loaded.allowances == 100;
  }

  static int checkJobArmor( Entity::Player& player, uint32_t id )
  {
    struct Pickup { uint8_t seq; uint32_t actor; uint16_t scene; uint32_t item; };
    // Visit parallel objectives out of order. Guarded caches start after the kills.
    struct Hunt { uint32_t upgradedHead; std::vector< Pickup > pickups; };
    static const std::map< uint32_t, Hunt > hunts = {
      { 65768, { 7953, { { 4, 2005006, 13, 7893 }, { 6, 2005007, 22, 7889 }, { 8, 2005008, 31, 7891 }, { 10, 2005009, 40, 7892 } } } },
      { 66588, { 6054, { { 1, 2002310, 10, 3891 }, { 1, 2002308, 4, 3460 }, { 1, 2002309, 7, 3684 }, { 4, 2002311, 23, 2899 } } } },
      { 66594, { 6049, { { 1, 2002350, 10, 3889 }, { 1, 2002348, 4, 3458 }, { 1, 2002351, 13, 2897 }, { 1, 2002349, 7, 3682 } } } },
      { 66601, { 6059, { { 2, 2002448, 7, 3890 }, { 2, 2002548, 3, 3459 }, { 2, 2002447, 5, 3683 }, { 5, 1007877, 18, 2898 } } } },
      { 66606, { 6064, { { 4, 1007858, 6, 3461 }, { 6, 1007859, 8, 3685 }, { 8, 1007860, 10, 3892 } } } },
      { 66613, { 6079, { { 1, 2002436, 5, 3895 }, { 1, 2002434, 3, 3690 }, { 1, 2002435, 4, 3464 }, { 4, 2002437, 16, 2903 } } } },
      { 66618, { 6074, { { 1, 2002397, 5, 3463 }, { 1, 2002396, 3, 3687 }, { 1, 2002398, 7, 3894 }, { 5, 2002400, 21, 2902 } } } },
      { 66625, { 6069, { { 1, 2002530, 8, 2901 }, { 1, 2002527, 2, 3462 }, { 1, 2002529, 6, 3893 }, { 1, 2002528, 4, 3686 } } } },
      { 66630, { 6084, { { 3, 1006789, 4, 3465 }, { 5, 1006790, 6, 3688 }, { 7, 1006791, 8, 3896 }, { 8, 1006725, 9, 2904 } } } },
      { 66636, { 6089, { { 3, 1003818, 13, 3466 }, { 4, 1004093, 16, 2905 }, { 5, 1000691, 19, 3689 }, { 6, 1000357, 21, 3897 } } } },
    };
    const auto hunt = hunts.find( id );
    if( hunt == hunts.end() )
      return 0;
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& manager = Common::Service< Manager::QuestMgr >::ref();
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    auto script = scripts.getNativeScriptHandler().getScript< ScriptAPI::QuestScript >( id );
    auto& quest = player.getQuestByIndex( 0 );
    const auto shortId = static_cast< uint16_t >( id );
    player.setConfigFlags( 0 );
    std::map< uint32_t, uint32_t > items;
    // A save already at turn-in can still recover every missed pickup.
    quest = Quest( shortId, 255, 0 );
    if( !script || !manager.prepareQuestRewards( player, shortId, 0, items ) )
      return __LINE__;
    for( auto step : hunt->second.pickups )
      if( !items.count( step.item ) )
        return __LINE__;

    uint8_t previous = 0;
    for( auto step : hunt->second.pickups )
    {
      if( previous != step.seq )
      {
        quest = Quest( shortId, step.seq, 0 );
        if( id == 66588 || id == 66594 )
        {
          quest.setUI8E( 0xff );
          auto guards = id == 66594 ? 2 : 1;
          quest.setUI8AL( guards );
          quest.setUI8BH( guards );
          quest.setUI8BL( guards );
          quest.setUI8CH( guards );
        }
      }
      auto collect = [ & ]( uint8_t error ) {
        events.eventStart( player, step.actor, id, Event::EventHandler::Talk, 0, 0 );
        if( id == 66618 )
          script->onEmote( quest, step.actor, 58, player );
        else if( id == 66613 )
          script->onEventItem( quest, player, step.actor );
        else
          script->onTalk( quest, player, step.actor );
        if( player.getCurrentAction() )
        {
          player.getCurrentAction()->execute();
          player.setCurrentAction( nullptr );
        }
        auto answer = [ & ]( uint16_t scene, uint8_t code ) {
          auto event = player.getEvent( id );
          if( !event || !event->acceptsReturn( scene ) )
            return false;
          events.handleReturnEventScene( player, id, scene, code, 2, { 1, 0 } );
          return true;
        };
        return ( id != 66636 || answer( step.scene - 1, Common::EVENT_SCENE_SUCCESS ) ) && answer( step.scene, error );
      };
      auto count = [ & ] { return player.getSlotsOfItemsInInventory( step.item ).size(); };
      const auto before = quest;
      if( count() || !collect( Common::EVENT_SCENE_ERROR_USER_CANCEL ) || count() || quest != before )
        return __LINE__;
      if( id == 66606 && !previous )
      {
        for( auto bag : { Common::Bag0, Common::Bag1, Common::Bag2, Common::Bag3 } )
          for( uint16_t slot = 0; slot < 25; ++slot )
            player.updateContainer( bag, slot, make_Item( 4551, 1 ) );
        if( !collect( Common::EVENT_SCENE_SUCCESS ) || count() || quest != before )
          return __LINE__;
        for( uint16_t slot = 0; slot < 8; ++slot )
          player.updateContainer( Common::Bag0, slot, nullptr );
      }
      if( !collect( Common::EVENT_SCENE_SUCCESS ) || count() != 1 || quest == before )
        return __LINE__;
      previous = step.seq;
    }
    if( !Manager::QuestMgr::giveQuestRewardItem( player, id, "RITEM0" ) )
      return __LINE__;
    quest.setSeq( 255 );
    if( !manager.prepareQuestRewards( player, shortId, 0, items ) )
      return __LINE__;
    for( auto step : hunt->second.pickups )
      if( items.count( step.item ) || player.getSlotsOfItemsInInventory( step.item ).size() != 1 )
        return __LINE__;
    if( id == 66606 && ( items.size() != 5 || !items.count( 2900 ) ) )
      return __LINE__;

    // The i90 pieces are fixed rewards. NIN receives them one quest later,
    // BLM one quest earlier. The body is a separate level 50 reward.
    if( id == 65768 || id == 66613 )
    {
      const auto other = static_cast< uint16_t >( id == 65768 ? 65769 : 66612 );
      if( !items.empty() || !manager.prepareQuestRewards( player, other, 0, items ) )
        return __LINE__;
    }
    for( auto offset : { 0, 2, 3, 4 } )
      if( items[ hunt->second.upgradedHead + offset ] != 1 )
        return __LINE__;
    quest = Quest( 0, 0, 0 );
    return 0;
  }

  static bool testWailerCure()
  {
    auto& zones = Common::Service< Manager::TerritoryMgr >::ref();
    auto area = zones.getTerritoryByTypeId( 152 );
    if( !area ) area = zones.createTerritoryInstance( 152 );
    if( !area ) return false;
    auto caster = Entity::make_Player();
    caster->setId( 0x1000000e );
    caster->initInventory();
    caster->setTerritoryId( area->getGuId() );
    caster->setTerritoryTypeId( 152 );
    caster->setClassJob( Common::ClassJob::Conjurer );
    caster->setLevel( 15 );
    caster->setLookAt( Common::CharaLook::Tribe, 1 );
    caster->updateContainer( Common::GearSet0, Common::MainHand, make_Item( 1, 1995 ) ); // Weathered Cane
    caster->calculateStats();
    caster->resetHp();
    caster->resetMp();
    caster->setPos( { -232.f, 18.3f, 245.7f }, false );
    constexpr uint64_t wailer = ( 1ull << 32 ) | 3854494;
    auto& quest = caster->getQuestByIndex( 0 );
    auto ready = [&]( uint32_t spell, uint64_t target ) {
      Action::Action action( caster, spell, 0 );
      action.setTargetId( target );
      return action.init() && action.preCheck();
    };
    auto failure = [&]( int line ) {
      Logger::error( "Wailer Cure check failed at {}, seq {}, HP {}, MP {}, zone {}", line, quest.getSeq(),
                     caster->getHp(), caster->getMp(), caster->getTerritoryTypeId() );
      return false;
    };
    if( ready( 120, wailer ) ) return failure( __LINE__ );
    quest = Quest( 92, 4, 0 );
    if( ready( 120, ( 1ull << 32 ) | 3891735 ) || ready( 135, wailer ) ) return failure( __LINE__ );
    const auto mp = caster->getMp();
    for( int attempt = 0; attempt < 3; ++attempt )
    {
      Action::Action cure( caster, 120, 0 );
      cure.setTargetId( wailer );
      if( !cure.init() || !cure.preCheck() ) return failure( __LINE__ );
      if( attempt == 0 ) cure.setInterrupted( Common::ActionInterruptType::RegularInterrupt );
      if( attempt == 1 ) caster->setPos( { -132.f, 18.3f, 245.7f }, false );
      cure.execute();
      if( attempt < 2 && ( quest.getSeq() != 4 || caster->getMp() != mp ) ) return failure( __LINE__ );
      caster->setPos( { -232.f, 18.3f, 245.7f }, false );
    }
    if( quest.getSeq() != 5 || caster->getMp() >= mp || ready( 120, wailer ) ) return failure( __LINE__ );
    return true;
  }

  bool testJobUnlocks()
  {
    if( !testWailerCure() )
    {
      Logger::error( "Trial by Water Cure target or impact check failed" );
      return false;
    }
    Logger::info( "Trial by Water Cure targeting, interrupt, range and impact passed" );
    auto& exd = Common::Service< Data::ExdData >::ref();
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    auto& maps = Common::Service< Manager::MapMgr >::ref();
    auto& territories = Common::Service< Manager::TerritoryMgr >::ref();
    auto enter = [ & ]( Entity::Player& player, uint32_t layout ) {
      auto point = exd.getRow< Excel::Level >( layout );
      if( !point )
        return false;
      const auto& pos = point->data();
      auto area = territories.getTerritoryByTypeId( pos.TerritoryType );
      if( !area )
        area = territories.createTerritoryInstance( pos.TerritoryType );
      if( !area )
        return false;
      player.setTerritoryId( area->getGuId() );
      player.setTerritoryTypeId( pos.TerritoryType );
      player.setPos( { pos.TransX, pos.TransY, pos.TransZ }, false );
      return true;
    };
    auto talk = [ & ]( Entity::Player& player, uint32_t layout, uint32_t id ) {
      events.eventStart( player, layout, id, Event::EventHandler::Talk, 0, 0 );
      const bool handled = scripts.onTalk( player, layout, id );
      events.checkEvent( player, id );
      return handled && player.getEvent( id );
    };
    auto answer = [ & ]( Entity::Player& player, uint32_t id, uint16_t scene, uint32_t result ) {
      auto event = player.getEvent( id );
      if( !event || !event->acceptsReturn( scene ) )
        return false;
      events.handleReturnEventScene( player, id, scene, Common::EVENT_SCENE_SUCCESS, 2, { result, 0 } );
      return true;
    };
    {
      struct Reception { uint32_t intro, layout; };
      const Reception guilds[] = {
        { 65637, 5013509 }, { 65713, 3279279 }, { 65714, 2360563 }, { 65715, 1673096 },
        { 65716, 1141271 }, { 65717, 1141208 }, { 65718, 1161195 }, { 65719, 3642535 },
        { 65720, 1141127 }, { 65721, 1673109 }, { 65722, 1673110 }, { 65723, 3643124 },
        { 65724, 1143829 }, { 65725, 3643128 }, { 65726, 3643126 }, { 65727, 1673086 },
        { 65728, 3643127 }, { 65729, 1143529 }, { 65987, 1673275 }, { 66670, 2470138 }
      };
      auto player = Entity::make_Player();
      player->setId( 0x1000000f );
      player->setClassJob( Common::ClassJob::Gladiator );
      player->setLevel( 9 );
      player->initInventory();
      player->setLoadingComplete( true );
      for( auto [ intro, layout ] : guilds )
      {
        if( !enter( *player, layout ) )
          return false;
        for( int attempt = 0; attempt < 2; ++attempt )
          if( !talk( *player, layout, intro ) || !answer( *player, intro, 0, 1 ) ||
              player->isQuestCompleted( intro ) || player->hasQuest( intro ) || player->getEventCount() )
          {
            Logger::error( "Guild introduction {} bypassed or missed locked dialogue", intro );
            return false;
          }
      }

      // A stale completion on an old save must not unlock enrollment either.
      player->setLevel( 10 );
      for( auto [ id, layout ] : { Reception{ 66144, 3643124 }, Reception{ 66133, 3643127 }, Reception{ 66070, 3643128 } } )
      {
        auto row = exd.getRow< Excel::Quest >( id );
        if( !row || !enter( *player, layout ) )
          return false;
        player->updateQuestsCompleted( row->data().PrevQuest[ 0 ] );
        if( maps.canAcceptQuest( *player, id, row->data() ) || talk( *player, layout, id ) || player->hasQuest( id ) )
          return false;
      }
      player->updateQuestsCompleted( 65797 ); // Ul'dah's Most Wanted, starting Gladiator route.
      if( !player->hasReward( Common::UnlockEntry::GearSets ) ||
          !enter( *player, 3643126 ) || !talk( *player, 3643126, 65726 ) ||
          !answer( *player, 65726, 0, 1 ) || !player->isQuestCompleted( 65726 ) )
      {
        Logger::error( "Guild introduction failed after the level 10 Gladiator quest, Gear Sets = {}",
                       player->hasReward( Common::UnlockEntry::GearSets ) );
        return false;
      }
      if( !enter( *player, 3643124 ) || !talk( *player, 3643124, 66144 ) ||
          !answer( *player, 66144, 0, 1 ) || !player->hasQuest( 66144 ) )
      {
        Logger::error( "Goldsmith enrollment failed after unlocking Gear Sets" );
        return false;
      }
      player->removeQuest( static_cast< uint16_t >( 66144 ) );
      Logger::info( "20 locked guild conversations, stale enrollment and Gear Sets unlock passed" );
    }
    for( uint32_t id : { 65797u, 65824u } )
    {
      auto player = Entity::make_Player();
      player->setId( 0x1000000f );
      player->setClassJob( Common::ClassJob::Gladiator );
      player->setLevel( 10 );
      player->initInventory();
      player->setLoadingComplete( true );
      auto& quest = player->getQuestByIndex( 0 );
      quest = Quest( static_cast< uint16_t >( id ), 4, 0 );
      constexpr uint32_t bruce = 3978717;
      const uint16_t scene = id == 65797 ? 7 : 8;
      if( !enter( *player, bruce ) )
        return false;
      for( int attempt = 0; attempt < 2; ++attempt )
        if( !talk( *player, bruce, id ) || !answer( *player, id, scene, 0 ) ||
            quest.getSeq() != 4 || player->getEvent( id ) )
        {
          Logger::error( "Bruce optional dialogue failed on quest {}", id );
          return false;
        }
      quest.setSeq( 5 );
      if( !talk( *player, bruce, id ) || !answer( *player, id, scene + 1, 0 ) || quest.getSeq() != 255 )
        return false;
      Logger::info( "Bruce optional and post-battle dialogue passed for {}", id );
    }
    for( unsigned first : { 0u, 1u } )
    {
      constexpr uint32_t id = 65792, merchant = 3968832;
      constexpr uint32_t sacks[] = { 3972501, 3972503 }, actors[] = { 3968834, 4148249 };
      auto player = Entity::make_Player();
      player->setId( 0x1000000f );
      player->setClassJob( Common::ClassJob::Gladiator );
      player->setLevel( 5 );
      player->initInventory();
      player->setLoadingComplete( true );
      auto& quest = player->getQuestByIndex( 0 );
      quest = Quest( static_cast< uint16_t >( id ), 5, 0 );
      auto failed = [&]( int line ) {
        Logger::error( "Caravan Sack order {} seq {} failed at {}", first, quest.getSeq(), line );
        return false;
      };
      quest.setBitFlag8( first + 1, true );
      if( !enter( *player, merchant ) || !talk( *player, merchant, id ) ||
          !answer( *player, id, 28, 0 ) || quest.getSeq() != 6 || quest.getUI8F() )
        return failed( __LINE__ );
      auto zone = territories.getTerritoryByGuId( player->getTerritoryId() );
      // A saved emote bit or abandoned ambush must not hide an unearned sack.
      quest.setBitFlag8( first + 1, true );
      if( quest.getClientQuestData().c.UI8F )
        return failed( __LINE__ );
      for( unsigned site : { first, 1u - first } )
      {
        const auto layout = sacks[ site ];
        const auto scene = 32 + site * 2;
        if( !enter( *player, layout ) )
          return failed( __LINE__ );
        auto gather = [&]( bool cancel = false ) {
          if( !talk( *player, layout, id ) || !player->getCurrentAction() || player->getCurrentAction()->getId() != 6 )
            return false;
          player->getCurrentAction()->execute();
          player->setCurrentAction( nullptr );
          events.checkEvent( *player, id );
          if( !answer( *player, id, scene, 0 ) )
            return false;
          if( !cancel )
            return answer( *player, id, scene + 1, 0 );
          events.handleReturnEventScene( *player, id, scene + 1, Common::EVENT_SCENE_ERROR_USER_CANCEL, 0, {} );
          return !player->getEvent( id );
        };
        auto enemy = [&] { return zone->getActiveBNpcByLayoutIdAndTriggerOwner( actors[ site ], player->getId() ); };
        if( !gather( true ) || enemy() || !gather() || !enemy() )
          return failed( __LINE__ );
        auto mob = enemy();
        if( site == first )
        {
          if( !gather() || enemy() != mob || quest.getClientQuestData().c.UI8F )
            return failed( __LINE__ );
          mob->hateListClear();
          zone->removeActor( mob );
          if( !gather() || !enemy() || enemy() == mob )
            return failed( __LINE__ );
          mob = enemy();
        }
        scripts.onBNpcKill( { *player, *mob } );
        scripts.onBNpcKill( { *player, *mob } );
        mob->hateListClear();
        zone->removeActor( mob );
        if( site == first )
        {
          const auto client = quest.getClientQuestData();
          if( quest.getSeq() != 6 || client.b.UI8AH != 1 || client.b.UI8BL != 1 ||
              client.c.UI8F != ( 0x80 >> site ) || talk( *player, layout, id ) )
            return failed( __LINE__ );
          if( !first )
          {
            // Old code wrote both interaction bits and the total to BH.
            quest.setBitFlag8( 2, true );
            quest.setUI8BH( 1 );
            if( quest.getClientQuestData().c.UI8F != 0x80 || quest.getClientQuestData().b.UI8BH )
              return failed( __LINE__ );
          }
        }
      }
      if( quest.getSeq() != 7 || quest.getClientQuestData().b.UI8BH != 2 || !enter( *player, merchant ) ||
          !talk( *player, merchant, id ) || !answer( *player, id, 40, 1 ) ||
          !answer( *player, id, 41, 0 ) || quest.getSeq() != 255 )
        return failed( __LINE__ );
      Logger::info( "Caravan Sack order {} passed retry, unique kills and merchant turn-in", first );
    }
    {
      constexpr uint32_t id = 65856, wystan = 3815997;
      auto player = Entity::make_Player();
      player->setId( 0x1000000f );
      player->setClassJob( Common::ClassJob::Gladiator );
      player->setLevel( 9 );
      player->setLoadingComplete( true );
      player->initInventory();
      auto& quest = player->getQuestByIndex( 0 );
      quest = Quest( static_cast< uint16_t >( id ), 1, 0 );
      auto failed = [&]( int line ) {
        Logger::error( "Way Down in the Hole sequence {} failed at {}", quest.getSeq(), line );
        return false;
      };
      if( !enter( *player, wystan ) || !talk( *player, wystan, id ) || !answer( *player, id, 2, 0 ) ||
          quest.getSeq() != 2 || quest.getUI8CL() != 4 )
        return failed( __LINE__ );
      if( !talk( *player, 3841641, id ) || !answer( *player, id, 6, 0 ) || quest.getUI8CL() != 4 ||
          player->getEventCount() )
        return failed( __LINE__ );
      struct Delivery { uint32_t layout; uint16_t scene; };
      uint8_t left = 4;
      for( auto [ layout, scene ] : { Delivery{ 3841641, 6 }, Delivery{ 3841645, 12 },
                                     Delivery{ 3841638, 3 }, Delivery{ 3841642, 9 } } )
      {
        if( !talk( *player, layout, id ) || !answer( *player, id, scene, 1 ) ||
            !answer( *player, id, scene + 1, 0 ) || quest.getUI8CL() != --left ||
            quest.getClientQuestData().b.UI8CL != left || quest.getSeq() != ( left ? 2 : 3 ) || talk( *player, layout, id ) )
          return failed( __LINE__ );
        if( left && ( !talk( *player, wystan, id ) || !answer( *player, id, 15, 0 ) ||
                     quest.getSeq() != 2 || quest.getUI8CL() != left ) )
          return failed( __LINE__ );
      }
      if( !talk( *player, wystan, id ) || !answer( *player, id, 16, 0 ) || quest.getSeq() != 4 ||
          !talk( *player, 3817007, id ) || !answer( *player, id, 17, 0 ) || quest.getSeq() != 4 )
        return failed( __LINE__ );
      quest.setSeq( 6 );
      if( !talk( *player, wystan, id ) )
        return failed( __LINE__ );
      auto cue = player->getEvent( 66636 );
      if( !cue || cue->getActorId() != wystan || !cue->acceptsReturn( 22 ) ||
          answer( *player, id, 27, 0 ) || !answer( *player, 66636, 22, 0 ) ||
          player->getEvent( 66636 ) || quest.getSeq() != 6 || player->hasQuest( static_cast< uint16_t >( 66636 ) ) ||
          !answer( *player, id, 27, 0 ) || quest.getSeq() != 255 || player->getEventCount() )
        return failed( __LINE__ );
      Logger::info( "Way Down in the Hole passed cookie trades, cancellation, reminder, ruins and Wystan turn before rescue dialogue" );
    }
    {
      constexpr uint32_t id = 66079, monument = 4081044;
      auto player = Entity::make_Player();
      player->setId( 0x1000000f );
      player->setClassJob( Common::ClassJob::Marauder );
      player->setLevel( 10 );
      player->setLoadingComplete( true );
      player->initInventory();
      auto& quest = player->getQuestByIndex( 0 );
      quest = Quest( static_cast< uint16_t >( id ), 1, 0 );
      auto failed = [&]( int line ) {
        Logger::error( "Lurkers in the Grotto sequence {} failed at {}", quest.getSeq(), line );
        return false;
      };
      if( !enter( *player, monument ) ) return failed( __LINE__ );
      // Declining the prompt must leave the monument usable.
      for( int attempt = 0; attempt < 2; ++attempt )
      {
        if( !talk( *player, monument, id ) || !player->getCurrentAction() ||
            player->getCurrentAction()->getId() != 16 )
          return failed( __LINE__ );
        player->getCurrentAction()->execute();
        player->setCurrentAction( nullptr );
        events.checkEvent( *player, id );
        if( !answer( *player, id, 2, 0 ) || !answer( *player, id, 3, attempt ) ||
            player->getEvent( id ) || quest.getSeq() != 1 ||
            ( player->getPrevTerritoryTypeId() == 134 ) != ( attempt == 1 ) )
          return failed( __LINE__ );
      }
      // The duty victory and wipe paths are covered by testQuestBattles.
      auto& warps = Common::Service< Manager::WarpMgr >::ref();
      warps.cancelWarp( *player );
      player->setLoadingComplete( true );
      quest.setSeq( 2 );
      events.eventStart( *player, player->getId(), id, Event::EventHandler::EnterTerritory, 0, 134 );
      scripts.onEnterTerritory( *player, id, 0, 0 );
      if( !answer( *player, id, 4, 0 ) || quest.getSeq() != 255 || quest.getUI8BH() != 1 )
        return failed( __LINE__ );
      warps.cancelWarp( *player );
      Logger::info( "Lurkers in the Grotto monument, retry and return passed" );
    }
    {
      constexpr uint32_t id = 66090;
      constexpr uint32_t sprites[] = { 4068746, 4068756, 4068761, 4068766 };
      auto player = Entity::make_Player();
      player->setId( 0x1000000f );
      player->initInventory();
      player->setClassJob( Common::ClassJob::Pugilist );
      player->setLevel( 5 );
      player->setLookAt( Common::CharaLook::Tribe, 1 );
      player->calculateStats();
      player->resetHp();
      player->setTp( 1000 );
      auto& quest = player->getQuestByIndex( 0 );
      quest = Quest( static_cast< uint16_t >( id ), 3, 0 );
      quest.setUI8CL( 1 );
      auto failed = [&]( int line ) {
        Logger::error( "Harder than Rock sequence {}, count {} failed at {}", quest.getSeq(), quest.getUI8AH(), line );
        return false;
      };
      for( uint32_t i = 0; i < 4; ++i )
      {
        const auto layout = 4068717u + i;
        const auto target = ( 1ull << 32 ) | layout;
        if( !enter( *player, layout ) ) return failed( __LINE__ );
        auto zone = territories.getTerritoryByGuId( player->getTerritoryId() );
        auto sprite = [&] { return zone->getActiveBNpcByLayoutIdAndTriggerOwner( sprites[ i ], player->getId() ); };
        scripts.onPlayerEventObjectHit( { *player, target, 54 } );
        if( sprite() || player->getEvent( id ) ) return failed( __LINE__ );
        if( i == 0 )
        {
          const auto pos = player->getPos();
          Action::Action missed( player, 53, 1 );
          missed.setTargetId( target );
          if( !missed.init() || !missed.preCheck() ) return failed( __LINE__ );
          player->setPos( pos + Common::Vector3{ 100.f, 0.f, 0.f }, false );
          missed.execute();
          if( !missed.isInterrupted() || sprite() || player->getEvent( id ) ) return failed( __LINE__ );
          player->setPos( pos, false );
        }
        Action::Action hit( player, 53, 1 );
        hit.setTargetId( target );
        if( !hit.init() || !hit.preCheck() ) return failed( __LINE__ );
        hit.execute();
        auto enemy = sprite();
        auto event = player->getEvent( id );
        const uint16_t scene = 14 + i * 2;
        if( hit.isInterrupted() || !enemy || enemy->getQuestTriggerId() != layout ||
            !event || event->getActorId() != target || event->getEventType() != Event::EventHandler::ActionResult ||
            !event->acceptsReturn( scene ) || quest.getUI8AH() != i )
          return failed( __LINE__ );
        // Even a canceled message cannot undo the ambush. Repeated hits and kills count once.
        const auto result = i == 0 ? Common::EVENT_SCENE_ERROR_USER_CANCEL : Common::EVENT_SCENE_SUCCESS;
        events.handleReturnEventScene( *player, id, scene, result, 0, {} );
        scripts.onPlayerEventObjectHit( { *player, target, 53 } );
        if( player->getEvent( id ) || sprite() != enemy ) return failed( __LINE__ );
        scripts.onBNpcKill( { *player, *enemy } );
        scripts.onBNpcKill( { *player, *enemy } );
        enemy->hateListClear();
        zone->removeActor( enemy );
        if( i < 3 && ( quest.getSeq() != 3 || quest.getUI8AH() != i + 1 ) ) return failed( __LINE__ );
      }
      if( quest.getSeq() != 255 || quest.getUI8BH() != 4 ) return failed( __LINE__ );
      Logger::info( "Harder than Rock Bootshine and four unique sprite kills passed" );
    }
    auto preview = [ & ]( Entity::Player& player, uint32_t layout, uint32_t id, const char* requirement ) {
      auto row = exd.getRow< Excel::Quest >( id );
      if( !row )
        return false;
      auto& quest = row->data();
      std::string reason;
      if( maps.questOfferState( player, id, quest.Client, quest, &reason ) != Event::EventHandler::QuestAvailability::Locked ||
          reason.find( requirement ) == std::string::npos )
        return false;
      auto icons = exd.getRow< Excel::EventIconType >( quest.IconType );
      const auto markers = maps.getMarkers( player, Manager::MapMgr::Quest );
      if( !icons || std::none_of( markers.begin(), markers.end(), [ & ]( const auto& marker ) {
            return marker.handlerId == id && marker.layoutId == layout &&
                   marker.iconId == icons->data().MapInvalid + 1u + quest.Repeatable;
          } ) )
        return false;
      // Neither closing the offer nor replying "accept" can start the quest.
      for( auto reply : { 0u, 1u } )
        if( !talk( player, layout, id ) || !answer( player, id, 0, reply ) ||
            player.getEvent( id ) || player.hasQuest( id ) || player.isQuestCompleted( id ) )
          return false;
      return true;
    };
    // Starting guilds use class IDs, which can differ from EXP indices.
    for( uint32_t id : { 65789, 66069, 65847, 65559, 65557, 65558, 65881, 65989 } )
    {
      auto player = Entity::make_Player();
      auto row = exd.getRow< Excel::Quest >( id );
      if( !row )
        return false;
      player->setClassJob( static_cast< Common::ClassJob >( row->data().ClassJobUnlock ) );
      player->setLevel( 1 );
      if( !maps.canAcceptQuest( *player, id, row->data() ) )
      {
        Logger::error( "Starting guild unavailable for quest {}", id );
        return false;
      }
    }
    constexpr uint32_t story = QuestRequirements::SylphManagement;
    auto& warps = Common::Service< Manager::WarpMgr >::ref();
    auto& tasks = Common::Service< Manager::TaskMgr >::ref();
    for( uint32_t oath : { 66219, 66220, 66221 } )
    {
      auto player = Entity::make_Player();
      player->setId( 0x1000000e );
      player->setClassJob( Common::ClassJob::Lancer );
      player->setLevel( 20 );
      if( !enter( *player, 4170057 ) || talk( *player, 4170057, story ) )
        return false;
      player->setConnected( true );
      const auto position = player->getPos() + Common::Vector3{ 1.f, 0.f, 0.5f };
      player->setPos( position, false );
      player->setRot( 0.5f );
      auto checkReturn = [ & ]( bool accepted ) {
        tasks.update( Common::Util::getTimeMs() );
        tasks.update( Common::Util::getTimeMs() + 1100 );
        return !player->getEventCount() && !player->isOccupiedByEvent() &&
               warps.acknowledgeWarp( *player ) == accepted && ( !accepted || warps.finishWarp( *player ) ) &&
               player->getTerritoryTypeId() == 212 && Common::Util::distance( player->getPos(), position ) < 0.01f &&
               player->getRot() == 0.5f;
      };
      player->updateQuestsCompleted( oath );
      if( !talk( *player, 4170057, story ) || !answer( *player, story, 0, 1 ) )
        return false;
      events.handleReturnEventScene( *player, story, 1, Common::EVENT_SCENE_ERROR_USER_CANCEL, 0, {} );
      if( player->hasQuest( story ) || !checkReturn( false ) ||
          !talk( *player, 4170057, story ) || !answer( *player, story, 0, 1 ) || !answer( *player, story, 1, 0 ) )
        return false;
      auto quest = player->getQuest( story );
      if( !quest || quest->getSeq() != 255 || !checkReturn( true ) || !enter( *player, 1141151 ) ||
          !talk( *player, 1141151, story ) || !answer( *player, story, 2, 0 ) || !player->hasQuest( story ) )
        return false;
      player->initInventory();
      player->updateContainer( Common::Currency, 0, make_Item( 1, 1 ) );
      if( !talk( *player, 1141151, story ) || !answer( *player, story, 2, 1 ) ||
          !player->isQuestCompleted( story ) || player->hasQuest( story ) || player->isOccupiedByEvent() )
        return false;
    }
    recordCoverage( story, Coverage::Interaction );
    Logger::info( "Sylph-management passed all three company paths, cancellation, Solar return warp and Vorsaile turn-in" );

    // Start at An Illuminati Incident. Exercise the real offer, journal and
    // reward callbacks. The two solo directors run separately in testQuestBattles.
    {
      auto player = Entity::make_Player();
      player->setId( 0x1000000f );
      player->setClassJob( Common::ClassJob::Paladin );
      player->setLevel( 60 );
      player->setLoadingComplete( true );
      player->initInventory();
      player->updateContainer( Common::Currency, 0, make_Item( 1, 1 ) );
      player->updateQuestsCompleted( 67193 );
      auto& journal = player->getQuestByIndex( 0 );
      auto& progress = player->getDutyProgress();
      uint32_t id = 0;
      auto failed = [ & ]( int line ) {
        Logger::error( "Heavensward story {} sequence {} failed at line {}", id, journal.getSeq(), line );
        return false;
      };
      auto offer = [ & ]( uint32_t quest, uint32_t layout ) {
        id = quest;
        auto row = exd.getRow< Excel::Quest >( id );
        if( !row || !enter( *player, layout ) ||
            maps.questOfferState( *player, id, row->data().Client, row->data() ) != Event::EventHandler::QuestAvailability::Available ||
            !talk( *player, layout, id ) || !answer( *player, id, 0, 1 ) )
          return false;
        // Reserve the in-memory slot to avoid inserting a test character's quest.
        journal = World::Quest( static_cast< uint16_t >( id ), 0, 0 );
        return answer( *player, id, 1, 0 ) && ( id != 67197 || answer( *player, id, 2, 0 ) ) &&
               journal.getSeq() != 0;
      };
      auto visit = [ & ]( uint32_t layout, std::initializer_list< uint16_t > scenes ) {
        warps.cancelWarp( *player );
        player->setLoadingComplete( true );
        if( !enter( *player, layout ) )
          return false;
        if( layout == 6082117 )
        {
          events.eventStart( *player, layout, id, Event::EventHandler::Talk, 0, 0 );
          scripts.onWithinRange( *player, id, layout, 0, 0, 0 );
        }
        else
          talk( *player, layout, id );
        if( auto action = player->getCurrentAction() )
        {
          action->execute();
          player->setCurrentAction( nullptr );
        }
        for( auto scene : scenes )
          if( !answer( *player, id, scene, 1 ) )
            return false;
        events.checkEvent( *player, id );
        return !player->getEvent( id );
      };
      auto defeat = [ & ]( std::initializer_list< uint32_t > layouts ) {
        auto zone = territories.getTerritoryByGuId( player->getTerritoryId() );
        for( auto layout : layouts )
        {
          auto enemy = zone->getActiveBNpcByLayoutIdAndTriggerOwner( layout, player->getId() );
          if( !enemy )
            return false;
          scripts.onBNpcKill( { *player, *enemy } );
        }
        return true;
      };
      auto arrive = [ & ]( uint32_t range, std::initializer_list< uint16_t > scenes ) {
        warps.cancelWarp( *player );
        player->setLoadingComplete( true );
        if( !enter( *player, range ) )
          return false;
        events.eventStart( *player, player->getId(), id, Event::EventHandler::EnterTerritory, 0, player->getTerritoryTypeId() );
        scripts.onEnterTerritory( *player, id, 0, 0 );
        for( auto scene : scenes )
          if( !answer( *player, id, scene, 1 ) )
            return false;
        return true;
      };
      auto clear = [ & ]( uint32_t duty, uint8_t sequence, uint16_t territory ) {
        if( journal.getSeq() != sequence || !progress.isUnlocked( duty ) || !progress.complete( *player, duty ) ||
            journal.getSeq() != sequence + 1 || player->getPrevTerritoryTypeId() != territory )
          return false;
        return !progress.complete( *player, duty ) && journal.getSeq() == sequence + 1;
      };
      auto finish = [ & ]( uint32_t layout, std::initializer_list< uint16_t > scenes ) {
        if( journal.getSeq() != 255 || !visit( layout, scenes ) || !player->isQuestCompleted( id ) )
          return false;
        warps.cancelWarp( *player );
        player->setLoadingComplete( true );
        return !player->hasQuest( id );
      };
      auto solo = [ & ]( uint32_t layout, uint16_t scene, uint16_t battleId, uint8_t next ) {
        if( !enter( *player, layout ) || !talk( *player, layout, id ) || !answer( *player, id, scene, 0 ) )
          return false;
        auto zone = territories.createQuestBattle( id, battleId );
        auto battle = zone ? zone->getAsQuestBattle() : nullptr;
        return battle && scripts.onDutyComplete( *battle, *player ) && journal.getSeq() == next;
      };

      for( auto locked : { 67203u, 67699u } )
      {
        auto row = exd.getRow< Excel::Quest >( locked );
        if( !row || maps.canAcceptQuest( *player, locked, row->data() ) )
          return failed( __LINE__ );
      }
      if( !offer( 67194, 5864082 ) || !visit( 5864038, { 4 } ) || !finish( 5864048, { 7 } ) )
        return failed( __LINE__ );
      if( !offer( 67195, 5864048 ) || !visit( 5860124, { 3 } ) || !visit( 5860200, {} ) ||
          !defeat( { 5860146, 5860149, 5860150 } ) || !finish( 5860124, { 15, 16 } ) )
        return failed( __LINE__ );
      if( !offer( 67196, 5851082 ) || !visit( 5851082, { 5 } ) || !visit( 5860256, { 9 } ) ||
          progress.isUnlocked( 31 ) || !visit( 5860268, { 13 } ) || !clear( 31, 4, 399 ) ||
          !arrive( 5860264, { 21 } ) || !finish( 5851082, { 25, 26 } ) )
        return failed( __LINE__ );
      if( !offer( 67197, 5851082 ) || !visit( 5860123, { 5 } ) || !visit( 5853388, { 7 } ) ||
          !finish( 5860592, { 9 } ) )
        return failed( __LINE__ );
      if( !offer( 67198, 5860625 ) || !visit( 5860707, { 9 } ) || !visit( 5860637, { 21 } ) ||
          !visit( 5860710, { 17 } ) || !visit( 5860551, { 19 } ) || !visit( 5863387, { 35 } ) ||
          !finish( 5860625, { 50 } ) )
        return failed( __LINE__ );
      if( !offer( 67199, 5860625 ) || !visit( 5860626, { 4 } ) || !visit( 5860625, { 9 } ) ||
          !arrive( 5873901, { 27 } ) || !visit( 5890651, { 38 } ) || !finish( 5867075, { 44 } ) )
        return failed( __LINE__ );
      if( !offer( 67200, 5867075 ) || !visit( 5916340, { 8 } ) || !visit( 5916341, { 10 } ) ||
          !visit( 5916342, { 12 } ) || !visit( 5916695, { 18 } ) || !visit( 5868098, { 24 } ) ||
          !finish( 5916695, { 30, 31, 32 } ) )
        return failed( __LINE__ );
      if( !offer( 67201, 5867475 ) || !visit( 5916697, { 8 } ) || !visit( 5867511, { 14, 15 } ) ||
          !visit( 5933502, { 22 } ) || !finish( 5867513, { 30 } ) )
        return failed( __LINE__ );
      if( !offer( 67202, 5867513 ) || !visit( 5867542, { 5 } ) || !visit( 5868104, {} ) ||
          !defeat( { 5868114, 5868113, 5868112 } ) || !visit( 5868102, {} ) || !defeat( { 5868108, 5868109 } ) ||
          !visit( 5868103, {} ) || !defeat( { 5868110, 5868111 } ) || !visit( 5867542, { 37, 38 } ) ||
          !finish( 5933503, { 42, 43 } ) )
        return failed( __LINE__ );
      if( !offer( 67203, 5918536 ) || !visit( 5867829, { 2 } ) || !visit( 5867837, { 6 } ) ||
          !defeat( { 5867945, 5867947, 5867948, 5867949, 5867950, 5867951, 5867952 } ) ||
          !solo( 5867837, 15, 110, 255 ) || !finish( 5868094, { 17 } ) )
        return failed( __LINE__ );
      if( !offer( 67204, 5868094 ) || !finish( 5854603, { 3 } ) )
        return failed( __LINE__ );
      if( !offer( 67205, 5867844 ) || !visit( 5867850, { 2 } ) ||
          !defeat( { 5872412, 5872413, 5872415, 5872416, 5872417, 5872419 } ) || !visit( 5867850, { 10 } ) ||
          progress.complete( *player, 20035 ) || !clear( 38, 3, 507 ) || !arrive( 5941504, { 12, 13 } ) ||
          !clear( 20035, 5, 433 ) || !arrive( 5873484, { 17 } ) || !finish( 5912493, { 19 } ) )
        return failed( __LINE__ );
      if( !offer( 67692, 5912493 ) || !visit( 5820725, { 2, 3 } ) || !visit( 6080405, { 6 } ) ||
          !visit( 5853051, { 13 } ) || !finish( 6080405, { 20 } ) )
        return failed( __LINE__ );
      if( !offer( 67693, 6080492 ) || !visit( 6080546, { 3 } ) || !visit( 5810995, { 5 } ) ||
          !finish( 6080633, { 6 } ) )
        return failed( __LINE__ );
      if( !offer( 67694, 6080633 ) || !visit( 6080649, { 4 } ) || !visit( 6083008, { 9 } ) ||
          !finish( 6080697, { 13 } ) )
        return failed( __LINE__ );
      if( !offer( 67695, 6080697 ) || !arrive( 6080829, { 4 } ) || !visit( 5860038, { 5 } ) ||
          !visit( 5800961, { 15, 16 } ) || !visit( 5796581, { 9, 10 } ) || !visit( 5796892, { 12, 13 } ) ||
          !visit( 6081205, { 22 } ) || !finish( 6081165, { 30 } ) )
        return failed( __LINE__ );
      if( !offer( 67696, 6082119 ) || !visit( 5802613, { 4 } ) || !visit( 6082117, {} ) ||
          !defeat( { 6082114, 6082115 } ) || !visit( 6082109, { 11 } ) || !finish( 6081178, { 13, 14 } ) )
        return failed( __LINE__ );
      if( !offer( 67697, 6081181 ) || !visit( 5810995, { 5, 6 } ) || !visit( 5859947, { 7 } ) ||
          !finish( 6080790, { 16 } ) )
        return failed( __LINE__ );
      if( !offer( 67698, 6080790 ) || !visit( 5895160, { 6 } ) || !visit( 6081064, { 20 } ) ||
          !visit( 6081067, { 22 } ) || !visit( 6081069, { 24 } ) || !visit( 6081084, { 34 } ) ||
          !visit( 6081140, { 45 } ) || !finish( 6080790, { 55 } ) )
        return failed( __LINE__ );
      if( !offer( 67699, 6080790 ) || !solo( 6081113, 6, 150, 2 ) || !arrive( 5860625, { 22 } ) ||
          !visit( 6081134, { 24 } ) || !finish( 6082717, { 34, 35, 36 } ) )
        return failed( __LINE__ );
      Logger::info( "Heavensward MSQ passed 20 chapters, three duty gates and both solo prompts" );
    }

    // A declined duty prompt must leave the journal ready to retry.
    struct Prompt { uint32_t quest, layout; uint8_t sequence, scene; };
    constexpr Prompt prompts[] = {
      { 66137, 5872086, 4, 19 },
      { 67212, 5860472, 3, 8 },
      { 67203, 5867837, 3, 15 },
      { 67219, 5854930, 1, 2 },
      { 67208, 5860082, 1, 5 },
      { 66122, 5905746, 1, 2 },
      { 67228, 5883204, 2, 10 },
      { 67238, 5920739, 4, 15 },
      { 67243, 5921030, 4, 14 },
      { 67549, 5926523, 1, 5 },
      { 67552, 5927102, 5, 22 },
      { 67555, 5933335, 2, 4 },
      { 67561, 5937551, 3, 11 },
      { 67231, 5883420, 4, 22 },
      { 67553, 5931998, 3, 7 },
      { 67559, 5935764, 4, 22 },
      { 67252, 5907687, 1, 3 },
      { 67564, 5900006, 1, 2 },
      { 67221, 5895565, 6, 30 },
      { 67233, 5920077, 1, 5 },
      { 67236, 5920815, 5, 20 },
      { 67240, 5920871, 2, 7 },
      { 67248, 5921119, 3, 13 },
      { 67224, 5895750, 5, 37 },
      { 67567, 5900061, 2, 4 },
      { 67254, 5907768, 3, 14 },
      { 67573, 5900390, 5, 18 },
      { 67592, 5922967, 5, 12 },
      { 67593, 5922978, 2, 4 },
      { 67597, 5930984, 2, 6 },
      { 67600, 5931187, 2, 4 },
      { 67570, 5900232, 7, 24 },
      { 67590, 5922572, 4, 11 },
      { 67594, 5922997, 5, 15 },
      { 67599, 5931160, 5, 35 },
      { 67699, 6081113, 1, 6 },
    };
    for( const auto& row : prompts )
    {
      auto player = std::make_shared< Entity::Player >();
      player->setId( 0x10000001 );
      player->setClassJob( Common::ClassJob::Paladin );
      player->setLevel( 60 );
      player->setLoadingComplete( true );
      auto& journal = player->getQuestByIndex( 0 );
      journal = World::Quest( static_cast< uint16_t >( row.quest ), row.sequence, 0 );
      if( !enter( *player, row.layout ) || !talk( *player, row.layout, row.quest ) ||
          !answer( *player, row.quest, row.scene, 0 ) || journal.getSeq() != row.sequence ||
          player->isOccupiedByEvent() )
      {
        Logger::error( "Duty entry or decline failed for {} at {}", row.quest, row.layout );
        return false;
      }
    }
    Logger::info( "Heavensward duty prompts and cancellation passed" );

    struct JobReward { uint32_t quest, layout; uint8_t scene; Common::ClassJob job; };
    constexpr JobReward jobRewards[] = {
      { 67232, 5919714, 21, Common::ClassJob::Machinist },
      { 67548, 5924268, 21, Common::ClassJob::Astrologian },
      { 67589, 5922556, 5, Common::ClassJob::Darkknight }
    };
    // Existing test databases can already contain character-zero rows.
    // Unlocking jobs on fresh in-memory players must not create any more.
    auto transientClassCount = []() -> int {
      auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
      auto row = db.queryOne( "SELECT COUNT(*) FROM characlass WHERE CharacterId = 0" );
      return row ? static_cast< int >( row->get< uint32_t >( 1 ) ) : -1;
    };
    const auto initialClasses = transientClassCount();
    if( initialClasses < 0 )
      return false;
    for( const auto& row : jobRewards )
    {
      auto player = std::make_shared< Entity::Player >();
      player->setId( 0x10000001 );
      player->setClassJob( Common::ClassJob::Paladin );
      player->setLevel( 50 );
      player->setLoadingComplete( true );
      player->initInventory();
      player->updateContainer( Common::Currency, 0, make_Item( 1, 1 ) );
      player->getQuestByIndex( 0 ) = World::Quest( static_cast< uint16_t >( row.quest ), 255, 0 );
      if( !enter( *player, row.layout ) || !talk( *player, row.layout, row.quest ) ||
          !answer( *player, row.quest, row.scene, 0 ) || player->isClassJobUnlocked( row.job ) ||
          !talk( *player, row.layout, row.quest ) || !answer( *player, row.quest, row.scene, 1 ) ||
          !player->isQuestCompleted( row.quest ) || !player->isClassJobUnlocked( row.job ) ||
          player->getLevelForClass( row.job ) != 30 || player->getLevel() != 50 )
      {
        Logger::error( "Heavensward job reward {} failed (completed {}, unlocked {}, level {}, current {})",
                       row.quest, player->isQuestCompleted( row.quest ), player->isClassJobUnlocked( row.job ),
                       player->getLevelForClass( row.job ), player->getLevel() );
        return false;
      }
    }
    if( transientClassCount() != initialClasses )
    {
      Logger::error( "Transient job unlocks changed the number of saved classes" );
      return false;
    }
    Logger::info( "Heavensward job crystals and starting levels passed" );

    struct Unlock
    {
      uint32_t id, prerequisite, giver, recipient;
      uint8_t primary, secondary, job, trade, reward;
    };
    constexpr Unlock unlocks[] = {
      { 66591, 65801, 3279279, 4253800, 1, 6, 19, 14, 15 }, // Paladin
      { 66597, 66103, 2360563, 4254631, 2, 4, 20, 8, 9 },   // Monk
      { 66585, 65855, 1673098, 4253717, 3, 1, 21, 0, 7 },   // Warrior
      { 66603, 65975, 1141274, 4254173, 4, 3, 22, 0, 19 },  // Dragoon
      { 66621, 65612, 1141211, 4254700, 5, 2, 23, 9, 10 },  // Bard
      { 66615, 65977, 1170796, 4254719, 6, 26, 24, 0, 6 },  // White Mage
      { 66609, 65889, 3642535, 4323301, 7, 5, 25, 0, 7 },   // Black Mage
      { 66627, 65997, 2470123, 4254780, 26, 7, 27, 0, 7 },  // Summoner
      { 66633, 65997, 1673275, 4254781, 26, 6, 28, 0, 12 }, // Scholar
      { 65748, 65691, 5013506, 5327230, 29, 2, 30, 0, 26 }  // Ninja
    };
    for( const auto& row : unlocks )
    {
      auto failed = [ & ]( int line ) {
        Logger::error( "Job unlock {} failed at line {}", row.id, line );
        return false;
      };
      auto player = Entity::make_Player();
      player->setId( 0x1000000e );
      player->initInventory();
      player->updateContainer( Common::Currency, 0, make_Item( 1, 1 ) );
      player->setMaxGearSets( 5 );
      player->setHp( 100 );
      const auto primary = static_cast< Common::ClassJob >( row.primary );
      const auto secondary = static_cast< Common::ClassJob >( row.secondary );
      const auto job = static_cast< Common::ClassJob >( row.job );
      player->setClassJob( secondary );
      player->setLevel( 15 );
      player->setClassJob( primary );
      player->setLevel( 30 );
      auto offer = [ & ] { return talk( *player, row.giver, row.id ); };
      if( !enter( *player, row.giver ) )
        return failed( __LINE__ );
      player->updateQuestsCompleted( row.prerequisite );
      if( offer() )
        return failed( __LINE__ );
      player->removeQuestsCompleted( row.prerequisite );
      player->updateQuestsCompleted( story );
      if( offer() )
        return failed( __LINE__ );
      player->updateQuestsCompleted( row.prerequisite );
      if( row.job == 27 )
      {
        if( !preview( *player, row.giver, row.id, "Embers" ) )
          return failed( __LINE__ );
        auto& duties = player->getDutyProgress();
        duties.unlock( *player, 20001 );
        duties.complete( *player, 20001 );
      }
      player->setLevel( 29 );
      if( offer() )
        return failed( __LINE__ );
      player->setLevel( 30 );
      player->setClassJob( secondary );
      player->setLevel( 14 );
      player->setClassJob( primary );
      if( !preview( *player, row.giver, row.id, "15" ) )
        return failed( __LINE__ );
      player->setClassJob( secondary );
      player->setLevel( 15 );
      player->setClassJob( primary );
      auto markers = maps.getMarkers( *player, Manager::MapMgr::Quest );
      if( std::none_of( markers.begin(), markers.end(), [ & ]( const auto& marker ) {
            return marker.handlerId == row.id && marker.layoutId == row.giver;
          } ) )
        return failed( __LINE__ );
      if( !offer() || !answer( *player, row.id, 0, 1 ) ||
          ( row.job != 21 && !answer( *player, row.id, 1, 0 ) ) )
        return failed( __LINE__ );
      auto slot = player->getQuestIndex( static_cast< uint16_t >( row.id ) );
      if( slot < 0 || player->getQuestByIndex( slot ).getSeq() != 1 )
        return failed( __LINE__ );

      auto& quest = player->getQuestByIndex( slot );
      auto speak = [ & ]( uint32_t layout, uint16_t scene, uint32_t result = 0 ) {
        return enter( *player, layout ) && talk( *player, layout, row.id ) && answer( *player, row.id, scene, result );
      };
      auto interact = [ & ]( uint32_t layout ) {
        if( !enter( *player, layout ) )
          return false;
        events.eventStart( *player, layout, row.id, Event::EventHandler::Talk, 0, 0 );
        if( !scripts.onTalk( *player, layout, row.id ) || !player->getCurrentAction() )
          return false;
        // Both quests use quest-defined SEARCH 1 at 2000ms.
        if( ( layout == 4305255 || layout == 4307733 ) &&
            ( player->getCurrentAction()->getId() != 1 ||
              player->getCurrentAction()->getCastTime() != 2000 ) )
          return false;
        player->getCurrentAction()->execute();
        player->setCurrentAction( nullptr );
        events.checkEvent( *player, row.id );
        return true;
      };
      auto use = [ & ]( uint32_t layout, uint32_t item, uint16_t scene ) {
        if( !enter( *player, layout ) )
          return false;
        events.eventStart( *player, layout, row.id, Event::EventHandler::ActionResult, 0, 0 );
        scripts.onEventItem( *player, item, row.id, layout );
        return answer( *player, row.id, scene, 0 );
      };
      auto defeat = [ & ]( std::initializer_list< uint32_t > layouts ) {
        auto zone = territories.getTerritoryByGuId( player->getTerritoryId() );
        const auto seq = quest.getSeq();
        for( auto layout : layouts )
        {
          auto enemy = zone->getActiveBNpcByLayoutIdAndTriggerOwner( layout, player->getId() );
          if( !enemy || !enemy->isAlive() || quest.getSeq() != seq )
            return false;
          scripts.onBNpcKill( { *player, *enemy } );
          enemy->hateListClear();
          zone->removeActor( enemy );
        }
        return true;
      };
      // Decline the duty prompt here and resume at the sequence validated
      // by the separate victory and wipe tests for each solo battle.
      switch( row.id )
      {
        case 66591:
          if( !speak( row.recipient, 2 ) || !interact( 4302757 ) || !answer( *player, row.id, 4, 0 ) ||
              !defeat( { 4302782, 4302786, 4302787 } ) || !use( 4302758, 2000822, 5 ) ||
              !answer( *player, row.id, 7, 0 ) || !speak( row.recipient, 10, 1 ) || !answer( *player, row.id, 11, 0 ) )
            return failed( __LINE__ );
          break;
        case 66597:
          if( !speak( row.recipient, 2 ) || !use( 4308108, 2000816, 4 ) || !interact( 4308110 ) ||
              !answer( *player, row.id, 5, 0 ) || quest.getSeq() != 3 )
            return failed( __LINE__ );
          quest.setSeq( 255 );
          break;
        case 66585:
          if( !speak( 4295523, 2 ) || !speak( 4295513, 3 ) || quest.getSeq() != 2 )
            return failed( __LINE__ );
          quest.setSeq( 3 );
          if( !speak( 4295519, 6 ) )
            return failed( __LINE__ );
          break;
        case 66603:
          if( !speak( row.recipient, 2 ) || !speak( 4307839, 5 ) || !speak( 4257011, 8 ) ||
              !speak( 4307839, 11 ) || !enter( *player, 4307733 ) )
            return failed( __LINE__ );
          scripts.onWithinRange( *player, row.id, 4307737, 0, 0, 0 );
          if( !defeat( { 4307738, 4307739 } ) || quest.getSeq() != 5 || !interact( 4307733 ) || !answer( *player, row.id, 16, 0 ) )
            return failed( __LINE__ );
          break;
        case 66621:
          if( !speak( row.recipient, 2 ) || !speak( 4305235, 3 ) || !interact( 4305255 ) ||
              !answer( *player, row.id, 4, 0 ) || !speak( 4305235, 7, 1 ) )
            return failed( __LINE__ );
          break;
        case 66615:
          if( !speak( 4306509, 2 ) || quest.getSeq() != 1 )
            return failed( __LINE__ );
          quest.setSeq( 255 );
          break;
        case 66609:
          if( !interact( 4323975 ) || !defeat( { 4308050, 4308051, 4308052 } ) ||
              !use( 4308038, 2000808, 3 ) || !answer( *player, row.id, 5, 0 ) || !speak( row.giver, 6 ) )
            return failed( __LINE__ );
          break;
        case 66627:
        case 66633:
          if( !speak( row.recipient, 2 ) || !speak( row.id == 66627 ? 4302291 : 4305741, 3 ) || quest.getSeq() != 2 )
            return failed( __LINE__ );
          quest.setSeq( 3 );
          if( !( row.id == 66627 ? speak( 4302291, 6 ) : speak( 4305751, 5 ) ) )
            return failed( __LINE__ );
          break;
        case 65748:
          if( !speak( 5327235, 2 ) || !speak( 5327236, 3 ) || !speak( 5327240, 4 ) ||
              !speak( 5327272, 8 ) || !speak( 5327245, 15 ) || !speak( 5327234, 22, 1 ) )
            return failed( __LINE__ );
          break;
      }
      if( quest.getSeq() != 255 || !enter( *player, row.recipient ) )
        return failed( __LINE__ );
      auto reward = [ & ]( uint32_t result ) {
        return talk( *player, row.recipient, row.id ) &&
               ( !row.trade || answer( *player, row.id, row.trade, 1 ) ) &&
               answer( *player, row.id, row.reward, result );
      };
      if( !reward( 0 ) || player->isClassJobUnlocked( job ) || player->getMaxGearSets() != 5 ||
          !reward( 1 ) || !answer( *player, row.id, row.reward + 1, 0 ) ||
          !player->isQuestCompleted( row.id ) || !player->isClassJobUnlocked( job ) ||
          player->getMaxGearSets() != 6 || player->isOccupiedByEvent() || offer() )
        return failed( __LINE__ );
      auto crystal = player->getItemAt( Common::ArmorySoulCrystal, 0 );
      if( !crystal || crystal->getId() != exd.getRow< Excel::ClassJob >( row.job )->data().JobCrystalItemId )
        return failed( __LINE__ );
      player->discardItem( Common::ArmorySoulCrystal, 0 );
      recordCoverage( row.id, Coverage::Interaction );
    }
    struct Followup { uint32_t id, giver; uint8_t job; };
    const Followup followups[] = {
      { 65750, 5327233, 30 }, // JobNin350
      { 65751, 5327230, 30 }, // JobNin351
      { 66586, 4253717, 21 }, // JobWar350
      { 66592, 4253800, 19 }, // JobPld350
      { 66598, 4254631, 20 }, // JobMnk350
      { 66604, 4254173, 22 }, // JobDrg350
      { 66610, 4323301, 25 }, // JobBlm350
      { 66616, 4254719, 24 }, // JobWhm350
      { 66622, 4254700, 23 }, // JobBrd350
      { 66628, 4254780, 27 }, // JobSmn350
      { 66634, 4254781, 28 }, // JobSch350
      { 66407, 3967939, 22 }, // GaiUsb502
      { 66408, 4248257, 22 }, // GaiUsb503
      { 66417, 4260838, 22 }, // GaiUsb512
      { 66412, 4100772, 22 }, // GaiUsb507
      { 66413, 4100772, 22 }, // GaiUsb508
      { 66414, 4100772, 22 }, // GaiUsb509
      { 66054, 4248257, 22 }, // ManFst401
      { 66419, 4260832, 22 }, // GaiUsb601
      { 66420, 4257008, 22 }, // GaiUsb602
      { 66422, 4260907, 22 }, // GaiUsb604
      { 66423, 4260916, 22 }, // GaiUsb605
      { 66425, 4260908, 22 }, // GaiUsb607
      { 66426, 4260909, 22 }, // GaiUsb608
      { 66432, 4261335, 22 }, // GaiUsb701
      { 66433, 4261335, 22 }, // GaiUsb702
      { 66446, 4261335, 22 }, // GaiUsb801
      { 66447, 4261335, 22 }, // GaiUsb802
      { 66448, 4261335, 22 }, // GaiUsb803
      { 66453, 4261335, 22 }, // GaiUsb808
      { 66460, 4261544, 22 }, // GaiUsb901
      { 66461, 4261569, 22 }, // GaiUsb902
      { 66462, 4261562, 22 }, // GaiUsb903
      { 66463, 4261551, 22 }, // GaiUsb904
      { 66473, 4261600, 22 }, // GaiUsb914
      { 65752, 5327230, 30 }, // JobNin400
      { 65753, 5327283, 30 }, // JobNin401
      { 66587, 4253717, 21 }, // JobWar400
      { 66593, 4253800, 19 }, // JobPld400
      { 66599, 4254631, 20 }, // JobMnk400
      { 66605, 4254173, 22 }, // JobDrg400
      { 66611, 4323301, 25 }, // JobBlm400
      { 66617, 4254719, 24 }, // JobWhm400
      { 66623, 4254700, 23 }, // JobBrd400
      { 66629, 4254780, 27 }, // JobSmn400
      { 66635, 4254781, 28 }, // JobSch400
      { 66474, 4261600, 22 }, // GaiUsc001
      { 66475, 4261630, 22 }, // GaiUsc002
      { 66476, 4261630, 22 }, // GaiUsc003
      { 66477, 4261568, 22 }, // GaiUsc004
      { 66488, 4261630, 22 }, // GaiUsc101
      { 66489, 4265780, 22 }, // GaiUsc102
      { 66490, 4260889, 22 }, // GaiUsc103
      { 66491, 4260889, 22 }, // GaiUsc104
      { 66492, 4260892, 22 }, // GaiUsc105
      { 66495, 4260889, 22 }, // GaiUsc108
      { 66496, 4266607, 22 }, // GaiUsc201
      { 66497, 4266607, 22 }, // GaiUsc202
      { 66498, 4266607, 22 }, // GaiUsc203
      { 66499, 4268612, 22 }, // GaiUsc204
      { 66503, 4268612, 22 }, // GaiUsc208
      { 66504, 4266607, 22 }, // GaiUsc301
      { 66507, 1146516, 22 }, // GaiUsc304
      { 66510, 4268754, 22 }, // GaiUsc307
      { 66511, 4265786, 22 }, // GaiUsc308
      { 66055, 4265780, 22 }, // ManFst404
      { 66056, 4277023, 22 }, // ManFst405
      { 66514, 4309241, 22 }, // GaiUsc403
      { 66516, 4260908, 22 }, // GaiUsc405
      { 66517, 4273884, 22 }, // GaiUsc406
      { 66518, 4273899, 22 }, // GaiUsc407
      { 66519, 4273899, 22 }, // GaiUsc408
      { 66520, 4274605, 22 }, // GaiUsc409
      { 66522, 4264515, 22 }, // GaiUsc411
      { 65768, 5327230, 30 }, // JobNin450
      { 65769, 5360271, 30 }, // JobNin451
      { 66588, 4253717, 21 }, // JobWar450
      { 66589, 4253717, 21 }, // JobWar451
      { 66594, 4253800, 19 }, // JobPld450
      { 66595, 4253800, 19 }, // JobPld451
      { 66600, 4254631, 20 }, // JobMnk450
      { 66601, 4254631, 20 }, // JobMnk451
      { 66606, 4254173, 22 }, // JobDrg450
      { 66607, 4254173, 22 }, // JobDrg451
      { 66612, 4254776, 25 }, // JobBlm450
      { 66613, 4254776, 25 }, // JobBlm451
      { 66618, 4254719, 24 }, // JobWhm450
      { 66619, 4254719, 24 }, // JobWhm451
      { 66624, 4254700, 23 }, // JobBrd450
      { 66625, 4254700, 23 }, // JobBrd451
      { 66630, 4254780, 27 }, // JobSmn450
      { 66631, 4254780, 27 }, // JobSmn451
      { 66636, 4254781, 28 }, // JobSch450
      { 66637, 4254781, 28 }, // JobSch451
      { 66537, 4277017, 22 }, // GaiUsc601
      { 66538, 4264515, 22 }, // GaiUsc602
      { 66539, 4264516, 22 }, // GaiUsc603
      { 66540, 4264515, 22 }, // GaiUsc604
      { 66541, 4321520, 22 }, // GaiUsc605
      { 66057, 4321520, 22 }, // ManFst407
      { 66058, 4264487, 22 }, // ManFst408
      { 66572, 4259225, 22 }, // GaiUsc901
      { 66573, 4265821, 22 }, // GaiUsc902
      { 66575, 4268906, 22 }, // GaiUsc904
      { 66578, 4268906, 22 }, // GaiUsc907
      { 66579, 4269938, 22 }, // GaiUsc908
      { 66582, 4269938, 22 }, // GaiUsc911
      { 65770, 5327230, 30 }, // JobNin500
      { 65771, 5327230, 30 }, // JobNin501
      { 66590, 4253717, 21 }, // JobWar500
      { 66596, 4253800, 19 }, // JobPld500
      { 66602, 4254631, 20 }, // JobMnk500
      { 66608, 4254173, 22 }, // JobDrg500
      { 66614, 4254776, 25 }, // JobBlm500
      { 66620, 4254719, 24 }, // JobWhm500
      { 66626, 4254700, 23 }, // JobBrd500
      { 66632, 4254780, 27 }, // JobSmn500
      { 67636, 4254780, 27 }, // JobSmn501
      { 67637, 4254780, 27 }, // JobSmn520
      { 67638, 5900157, 27 }, // JobSmn540
      { 67639, 5900157, 27 }, // JobSmn560
      { 67640, 5900157, 27 }, // JobSmn580
      { 67641, 5900157, 27 }, // JobSmn600
      { 66638, 4254781, 28 }, // JobSch500
      { 66672, 4270118, 22 }, // ManFst502
      { 66060, 4270118, 22 }, // ManFst503
    };
    bool valid = true;
    for( const auto& row : followups )
    {
      auto check = [ & ]() {
        auto player = Entity::make_Player();
        player->setId( 0x1000000e );
        player->initInventory();
        player->updateContainer( Common::Currency, 0, make_Item( 1, 1 ) );
        player->setMaxGearSets( 6 );
        player->setHp( 100 );
        auto sheet = exd.getRow< Excel::Quest >( row.id );
        if( !sheet || !enter( *player, row.giver ) )
          return __LINE__;
        auto& quest = sheet->data();
        player->setClassJob( static_cast< Common::ClassJob >( row.job ) );
        player->setLevel( quest.ClassLevel );
        auto available = [ & ] { return maps.canAcceptQuest( *player, row.id, quest ); };
        if( available() )
          return __LINE__;
        for( auto previous : quest.PrevQuest )
          if( previous )
            player->updateQuestsCompleted( previous );
        auto& duties = player->getDutyProgress();
        for( auto content : quest.InstanceContent )
          if( content )
          {
            if( available() )
              return __LINE__;
            duties.unlock( *player, content );
            duties.complete( *player, content );
          }
        player->setLevel( quest.ClassLevel - 1 );
        if( available() )
          return __LINE__;
        player->setLevel( quest.ClassLevel );
        if( !available() )
          return __LINE__;
        auto markers = maps.getMarkers( *player, Manager::MapMgr::Quest );
        if( std::none_of( markers.begin(), markers.end(), [ & ]( const auto& marker ) {
              return marker.handlerId == row.id && marker.layoutId == row.giver;
            } ) )
          return __LINE__;

        if( auto line = checkJobArmor( *player, row.id ) )
          return line;
        // The new job routes all start with an offer and acceptance scene.
        const bool continuation = ( row.id >= 65750 && row.id <= 65771 ) ||
                                  ( row.id >= 66586 && row.id <= 66608 ) ||
                                  ( row.id >= 66622 && row.id <= 66638 ) ||
                                  ( row.id >= 67636 && row.id <= 67641 );
        if( continuation )
        {
          auto start = [ & ] { return talk( *player, row.giver, row.id ); };
          player->setClassJob( Common::ClassJob::Lancer );
          player->setLevel( quest.ClassLevel );
          if( !preview( *player, row.giver, row.id, row.id == 66604 ? "DRG" : "Switch" ) )
            return __LINE__;
          player->setClassJob( static_cast< Common::ClassJob >( row.job ) );
          if( !start() || !answer( *player, row.id, 0, 0 ) || player->hasQuest( row.id ) ||
              !start() || !answer( *player, row.id, 0, 1 ) || !answer( *player, row.id, 1, 0 ) )
            return __LINE__;
          const auto slot = player->getQuestIndex( row.id );
          const bool direct = row.id == 65750 || row.id == 65752;
          if( slot < 0 || player->getQuestByIndex( slot ).getSeq() != ( direct ? 255 : 1 ) || available() )
            return __LINE__;
          if( row.id == 67640 || row.id == 67641 )
          {
            if( row.id == 67640 &&
                ( !enter( *player, 4254780 ) || !talk( *player, 4254780, row.id ) || !answer( *player, row.id, 2, 0 ) ||
                  !enter( *player, 5900157 ) || !start() || !answer( *player, row.id, 4, 0 ) ) )
              return __LINE__;
            // Declining the challenge must leave the retry prompt available.
            const auto layout = row.id == 67640 ? 5900166u : 5900016u;
            for( int attempt = 0; attempt < 2; ++attempt )
              if( !enter( *player, layout ) || !talk( *player, layout, row.id ) ||
                  !answer( *player, row.id, row.id == 67640 ? 7 : 2, 0 ) ||
                  player->getQuestByIndex( slot ).getSeq() != ( row.id == 67640 ? 3 : 1 ) )
                return __LINE__;
          }
          if( direct )
          {
            auto recipient = row.id == 65750 ? 5327230u : 5327283u;
            if( !enter( *player, recipient ) || !talk( *player, recipient, row.id ) ||
                !answer( *player, row.id, 3, 1 ) || !answer( *player, row.id, 4, 0 ) ||
                !player->isQuestCompleted( row.id ) )
              return __LINE__;
            recordCoverage( row.id, Coverage::Interaction );
          }
          else if( row.id == 66586 )
          {
            for( auto [ layout, scene ] : { std::pair{ 4126900, 2 }, std::pair{ 4254009, 3 }, std::pair{ 4296579, 4 } } )
              if( !enter( *player, layout ) || !talk( *player, layout, row.id ) || !answer( *player, row.id, scene, 0 ) )
                return __LINE__;
            if( player->getQuestByIndex( slot ).getSeq() != 2 || !enter( *player, 4296320 ) )
              return __LINE__;
            events.eventStart( *player, 4296320, row.id, Event::EventHandler::Talk, 0, 0 );
            scripts.onWithinRange( *player, row.id, 4296320, 0, 0, 0 );
            if( !answer( *player, row.id, 5, 0 ) )
              return __LINE__;
            auto zone = territories.getTerritoryByGuId( player->getTerritoryId() );
            auto enemy = zone->getActiveBNpcByLayoutIdAndTriggerOwner( 4296343, player->getId() );
            if( !enemy || !enemy->isAlive() )
              return __LINE__;
            scripts.onBNpcKill( { *player, *enemy } );
            enemy->hateListClear();
            zone->removeActor( enemy );
            if( player->getQuestByIndex( slot ).getSeq() != 255 || !enter( *player, row.giver ) || !start() ||
                !answer( *player, row.id, 18, 1 ) || !answer( *player, row.id, 19, 0 ) ||
                !player->isQuestCompleted( row.id ) || !player->hasReward( static_cast< Common::UnlockEntry >( 42 ) ) )
              return __LINE__;
            recordCoverage( row.id, Coverage::Interaction );
          }
          else if( row.id == 66607 )
          {
            auto& state = player->getQuestByIndex( slot );
            if( state.getUI8BH() != 1 )
              return __LINE__;
            state.setUI8BH( 0 );
            Common::Service< Manager::QuestMgr >::ref().sendQuestsInfo( *player );
            if( state.getSeq() != 1 || state.getUI8BH() != 1 )
              return __LINE__;
            if( !enter( *player, 4307783 ) || player->getTerritoryTypeId() != 155 ||
                events.getActorBaseId( 4307783 ) != 2002425 ||
                !talk( *player, 4307783, row.id ) || !player->getCurrentAction() ||
                player->getCurrentAction()->getId() != 37 )
              return __LINE__;
            player->getCurrentAction()->execute();
            player->setCurrentAction( nullptr );
            events.checkEvent( *player, row.id );
            if( !answer( *player, row.id, 3, 0 ) )
              return __LINE__;
            auto zone = territories.getTerritoryByGuId( player->getTerritoryId() );
            auto enemy = zone->getActiveBNpcByLayoutIdAndTriggerOwner( 4307786, player->getId() );
            if( !enemy || !enemy->isAlive() )
              return __LINE__;
            scripts.onBNpcKill( { *player, *enemy } );
            enemy->hateListClear();
            zone->removeActor( enemy );
            if( state.getSeq() != 255 || state.getUI8BH() != 1 ||
                !enter( *player, row.giver ) || !start() ||
                !answer( *player, row.id, 4, 1 ) || !answer( *player, row.id, 5, 0 ) ||
                state.getSeq() != 255 || state.getUI8BH() != 1 || !start() ||
                !answer( *player, row.id, 4, 1 ) || !answer( *player, row.id, 5, 1 ) ||
                !player->isQuestCompleted( row.id ) || player->isOccupiedByEvent() )
              return __LINE__;
            recordCoverage( row.id, Coverage::Interaction );
          }
          if( row.id != 66604 )
          {
            if( player->hasQuest( row.id ) )
              player->removeQuest( row.id );
            return 0;
          }
          if( !enter( *player, 4307740 ) || !talk( *player, 4307740, row.id ) ||
              !answer( *player, row.id, 2, 0 ) )
            return __LINE__;
          auto zone = territories.getTerritoryByGuId( player->getTerritoryId() );
          auto enemy = zone->getActiveBNpcByLayoutIdAndTriggerOwner( 4307741, player->getId() );
          if( !enemy || !enemy->isAlive() )
            return __LINE__;
          scripts.onBNpcKill( { *player, *enemy } );
          enemy->hateListClear();
          zone->removeActor( enemy );
          if( player->getQuestByIndex( slot ).getSeq() != 2 || !talk( *player, 4307740, row.id ) ||
              !answer( *player, row.id, 3, 0 ) || !enter( *player, row.giver ) || !start() ||
              !answer( *player, row.id, 4, 1 ) || !answer( *player, row.id, 5, 0 ) ||
              !player->isQuestCompleted( row.id ) || !player->hasReward( static_cast< Common::UnlockEntry >( 47 ) ) ||
              player->getMaxGearSets() != 6 || player->isOccupiedByEvent() )
            return __LINE__;
          recordCoverage( row.id, Coverage::Interaction );
        }
        return 0;
      };
      if( auto line = check() )
      {
        Logger::error( "ARR progression check {} failed at line {}", row.id, line );
        valid = false;
      }
    }
    if( !valid )
      return false;
    Logger::info( "ARR 35-50 job and main story offers, artifact sets, Embracing the Beast and Lance of Fury passed" );
    Logger::info( "All ten ARR job offers, level gates, soul crystals and gear sets passed" );
    return true;
  }

  static bool testBattleLeves( Sapphire::Territory& zone )
  {
    using namespace Network::ActorControl;
    if( !testLeveJournal() )
      return false;
    constexpr uint32_t bentbranch = 65756;
    constexpr uint32_t tierney = 1672782;
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    auto pPlayer = Entity::make_Player();
    pPlayer->setId( 0x10000001 );
    pPlayer->setTerritoryId( zone.getGuId() );
    pPlayer->setTerritoryTypeId( zone.getTerritoryTypeId() );
    pPlayer->setHp( 100 );

    auto& quest = pPlayer->getQuestByIndex( 0 );
    quest = World::Quest( 220, 1, 0 );
    auto& journal = pPlayer->getLeveJournal();
    auto state = [ & ]( uint16_t id, uint8_t sequence ) {
      auto entry = journal.find( id );
      return entry && entry->sequence == sequence;
    };
    BattleLeve::sendJournal( *pPlayer );
    if( journal.find( 546 ) || journal.allowances || journal.lastRefresh )
      return false;
    pPlayer->initInventory();
    // Keep gil in memory. Creating a currency item through addCurrency would
    // leave a global item in the empty character-zero fixture for shop tests.
    auto wallet = make_Item( 1, 1 );
    wallet->setStackSize( 100 );
    pPlayer->updateContainer( Common::Currency, 0, wallet );
    pPlayer->setClassJob( Common::ClassJob::Lancer );
    pPlayer->setLevel( 10 );
    pPlayer->setLoadingComplete( true );
    pPlayer->setPos( { 55.005f, -6.f, 40.809f }, false );
    auto talk = [ & ]( uint16_t scene ) {
      events.eventStart( *pPlayer, tierney, bentbranch, Event::EventHandler::Talk, 0, 0 );
      if( !scripts.onTalk( *pPlayer, tierney, bentbranch ) )
        return false;
      auto event = pPlayer->getEvent( bentbranch );
      if( !event || !event->acceptsReturn( scene ) )
        return false;
      events.handleReturnEventScene( *pPlayer, bentbranch, scene, 0, 0, {} );
      return true;
    };
    constexpr uint32_t assignmentId = 393217;
    constexpr uint32_t leveDirector = 0x80010002;
    static_assert( BattleLeve::DirectorId == leveDirector );
    auto acceptTrial = [ & ] {
      if( !talk( 1 ) )
        return false;
      auto list = pPlayer->getEvent( assignmentId );
      if( !list || !list->acceptsReturn( 3 ) || !list->getSceneYieldCallback() )
        return false;
      const auto balance = journal.allowances;
      auto page = list->getSceneYieldCallback()( *pPlayer, 0, { 0 } );
      if( page.size() != 3 || page[ 0 ] != 128 || page[ 2 ] != ( 546u << 16 ) )
        return false;
      events.handleYieldEventScene( *pPlayer, assignmentId, 3, 1, 1, { 537 } );
      if( journal.find( 537 ) || journal.allowances != balance )
        return false;
      for( int i = 0; i < 2; ++i )
        events.handleYieldEventScene( *pPlayer, assignmentId, 3, 1, 1, { 546 } );
      events.handleReturnEventScene( *pPlayer, assignmentId, 3, 0, 0, {} );
      if( !pPlayer->getEvent( bentbranch ) || !pPlayer->getEvent( bentbranch )->acceptsReturn( 2 ) )
        return false;
      events.handleReturnEventScene( *pPlayer, bentbranch, 2, 0, 0, {} );
      return state( 546, LeveEntry::Accepted ) && journal.allowances + 1 == balance && !pPlayer->isOccupiedByEvent();
    };
    if( BattleLeve::showTrialGuide( *pPlayer ) || !talk( 1 ) || !pPlayer->getEvent( assignmentId ) )
      return false;
    events.handleReturnEventScene( *pPlayer, assignmentId, 3, Common::EVENT_SCENE_ERROR_USER_CANCEL, 0, {} );
    if( quest.getSeq() != 1 || journal.find( 546 ) || journal.allowances != 3 || pPlayer->isOccupiedByEvent() || !acceptTrial() )
      return false;
    if( quest.getSeq() != 2 || !talk( 7 ) || pPlayer->getEvent( bentbranch ) ||
        pPlayer->isOccupiedByEvent() || !BattleLeve::showTrialGuide( *pPlayer ) )
      return false;
    if( !state( 546, LeveEntry::Accepted ) || journal.allowances != 2 )
      return false;
    // A save from before the journal migration only has the parent quest.
    journal.slots.fill( {} );
    BattleLeve::sendJournal( *pPlayer );
    if( !state( 546, LeveEntry::Accepted ) || journal.allowances != 2 )
      return false;
    auto assignment = [ & ] {
      events.eventStart( *pPlayer, tierney, assignmentId, Event::EventHandler::Talk, 0, 0 );
      const bool handled = scripts.onTalk( *pPlayer, tierney, assignmentId );
      events.checkEvent( *pPlayer, assignmentId );
      return handled;
    };
    if( !assignment() || pPlayer->getEvent( assignmentId ) || pPlayer->isOccupiedByEvent() ||
        !pPlayer->hasReward( static_cast< Common::UnlockEntry >( 5 ) ) )
      return false;
    const auto now = Common::Util::getTimeMs();
    auto enemies = [ & ] {
      std::vector< Entity::BNpcPtr > result;
      // Only count actors belonging to this trial, not ambient anoles.
      for( auto& [ id, pNpc ] : zone.getBNpcs() )
        if( pNpc->getTriggerOwnerId() == pPlayer->getId() && pNpc->getLayoutId() == 3244753 )
          result.push_back( pNpc );
      return result;
    };
    if( !BattleLeve::handleCommand( *pPlayer, "!leve 546" ) || !enemies().empty() )
      return false;
    const Common::Vector3 marker{ -135.631f, 0.643f, -110.114f };
    pPlayer->setPos( marker + Common::Vector3{ 30.f, 0.f, 0.f }, false );
    BattleLeve::update( *pPlayer, now );
    BattleLeve::handleJournal( *pPlayer, START_GUILDLEVE, 546, 5 );
    if( !enemies().empty() )
      return false;
    BattleLeve::handleJournal( *pPlayer, START_GUILDLEVE, 546, 4 );
    BattleLeve::handleJournal( *pPlayer, START_GUILDLEVE, 546, 2 );
    if( !enemies().empty() || !state( 546, LeveEntry::Active ) || journal.find( 546 )->wire().sequence != 1 ||
        journal.find( 546 )->wire().flags != 0x20 || journal.find( 546 )->flags != 4 ||
        pPlayer->isDirectorInitialized() || !BattleLeve::syncDirector( *pPlayer ) ||
        enemies().size() != 3 || enemies().front()->getLevel() != 12 ||
        !pPlayer->isDirectorInitialized() || pPlayer->getDirectorId() != leveDirector ||
        enemies().front()->getDirectorId() != leveDirector )
      return false;
    auto lowered = enemies().front();
    lowered->setHp( lowered->getMaxHp() / 2 );
    BattleLeve::handleJournal( *pPlayer, CHANGE_GUILDLEVE_DIFFICULTY, 546, 1 );
    BattleLeve::handleJournal( *pPlayer, CHANGE_GUILDLEVE_DIFFICULTY, 546, 3 );
    if( lowered->getLevel() != 9 || lowered->getHp() > lowered->getMaxHp() / 2 || !lowered->getHp() )
      return false;
    pPlayer->setPos( lowered->getPos() + Common::Vector3{ 0.f, 0.f, 2.f }, false );
    zone.pushActor( pPlayer );
    lowered->hateListAdd( pPlayer, 1 );
    BattleLeve::update( *pPlayer, now + 100 );
    BattleLeve::update( *pPlayer, now + 3100 );
    if( !lowered->getCurrentAction() || lowered->getCurrentAction()->getId() != 318 )
    {
      Logger::error( "Anole Stalker failed to start Frost Breath" );
      return false;
    }
    lowered->getCurrentAction()->interrupt();
    lowered->setCurrentAction( nullptr );
    lowered->hateListClear();
    zone.removeActor( pPlayer );
    BattleLeve::handleJournal( *pPlayer, RETIRE_GUILDLEVE, 546, 0 );
    if( !enemies().empty() || !state( 546, LeveEntry::Accepted ) || journal.allowances != 2 || pPlayer->getDirectorId() )
      return false;
    BattleLeve::handleJournal( *pPlayer, CANCEL_GUILDLEVE, 546, 0 );
    pPlayer->setPos( { 55.005f, -6.f, 40.809f }, false );
    if( journal.find( 546 ) || quest.getSeq() != 1 || !acceptTrial() || journal.allowances != 1 )
      return false;
    pPlayer->setPos( marker, false );
    pPlayer->setLevel( 9 );
    BattleLeve::update( *pPlayer, now );
    if( !enemies().empty() || !BattleLeve::handleCommand( *pPlayer, "!leve 546" ) || !enemies().empty() )
      return false;
    pPlayer->setLevel( 10 );
    BattleLeve::update( *pPlayer, now );
    if( !enemies().empty() )
      return false;
    BattleLeve::handleJournal( *pPlayer, START_GUILDLEVE, 546, 0 );
    // The reply can arrive after a transfer and before the next update.
    const auto trialZone = pPlayer->getTerritoryId();
    pPlayer->setTerritoryId( trialZone + 1 );
    const bool handled = BattleLeve::syncDirector( *pPlayer );
    pPlayer->setTerritoryId( trialZone );
    if( !handled || !enemies().empty() || pPlayer->getDirectorId() ||
        !state( 546, LeveEntry::Accepted ) || journal.allowances != 1 )
      return false;
    BattleLeve::handleJournal( *pPlayer, START_GUILDLEVE, 546, 0 );
    // Cancel during the initial Lua load. A late reply cannot start this attempt.
    if( !enemies().empty() || !BattleLeve::handleCommand( *pPlayer, "!leve cancel" ) ||
        pPlayer->getDirectorId() || BattleLeve::syncDirector( *pPlayer ) )
      return false;
    BattleLeve::update( *pPlayer, now + 100 );
    if( !enemies().empty() || !BattleLeve::handleCommand( *pPlayer, "!leve 546" ) )
      return false;
    if( !enemies().empty() || !BattleLeve::syncDirector( *pPlayer ) )
      return false;
    auto trial = enemies();
    if( trial.size() != 3 || trial.front()->getBNpcNameId() != 206 || trial.front()->getBNpcBaseId() != 53 ||
        !BattleLeve::syncDirector( *pPlayer ) )
      return false;
    for( const auto& target : trial )
      if( !zone.getNaviProvider()->isPointReachable( target->getPos(), marker ) )
        return false;
    // The party can kill a target the player never hit. Exercise the death
    // notification and a duplicate credit before timing out the first attempt.
    auto member = Entity::make_Player();
    member->setId( OfflinePartyDetail::FIRST_COMPANION_ID );
    member->setTerritoryId( zone.getGuId() );
    member->setTerritoryTypeId( zone.getTerritoryTypeId() );
    member->setHp( 100 );
    member->setPartyId( 42 );
    pPlayer->setPartyId( 42 );
    zone.pushActor( pPlayer );
    trial.front()->hateListAdd( member, 1 );
    trial.front()->takeDamage( trial.front()->getHp(), false );
    zone.removeActor( trial.front() );
    zone.removeActor( pPlayer );
    pPlayer->setPartyId( 0 );
    if( !quest.getBitFlag16( 1 ) && !quest.getBitFlag16( 2 ) && !quest.getBitFlag16( 3 ) )
      return false;
    BattleLeve::credit( *pPlayer, *trial.front() );
    BattleLeve::update( *pPlayer, now + 1201000 );
    BattleLeve::update( *pPlayer, now + 1201100 );
    if( quest.getUI8AL() || quest.getSeq() != 2 || !enemies().empty() )
      return false;
    // Revisit Tierney with saved progress. The reminder must not reset the hunt.
    pPlayer->setPos( { 55.005f, -6.f, 40.809f }, false );
    BattleLeve::update( *pPlayer, now + 1201200 );
    quest.setUI8AL( 1 ); // Simulate a pre-fix save with one credited anole.
    journal.find( 546 )->sequence = LeveEntry::Failed;
    if( !talk( 7 ) || quest.getUI8AL() || quest.getSeq() != 2 || pPlayer->getEvent( bentbranch ) ||
        !state( 546, LeveEntry::Accepted ) || journal.allowances != 1 )
      return false;
    pPlayer->setPos( marker, false );
    BattleLeve::update( *pPlayer, now + 1201300 );
    if( !enemies().empty() )
      return false;
    pPlayer->setLevel( 16 );
    BattleLeve::handleJournal( *pPlayer, START_GUILDLEVE, 546, 4 );
    if( !enemies().empty() || pPlayer->isDirectorInitialized() || !BattleLeve::syncDirector( *pPlayer ) )
      return false;
    trial = enemies();
    if( trial.size() != 2 || !pPlayer->isDirectorInitialized() || !BattleLeve::syncDirector( *pPlayer ) ||
        enemies().size() != 2 )
      return false;
    BattleLeve::credit( *pPlayer, *trial.front() );
    if( quest.getSeq() != 2 || quest.getUI8AL() )
      return false;
    auto last = trial.back();
    last->hateListAdd( pPlayer, 1 );
    last->setHp( last->getMaxHp() / 3 );
    BattleLeve::update( *pPlayer, Common::Util::getTimeMs() );
    if( !last->getController()->getPath().m_active )
      return false;
    last->hateListClear();
    BattleLeve::credit( *pPlayer, *last );
    BattleLeve::update( *pPlayer, Common::Util::getTimeMs() );
    auto prompt = pPlayer->getEvent( leveDirector );
    // With LEVE_RESULT_NONE (0) the client skips the prompt and returns no
    // arguments. Only LEVE_RESULT_SUCCEED (1) offers the return to Tierney.
    static_assert( BattleLeve::Success == 1 && BattleLeve::Retired == 2 && BattleLeve::FailedTimer == 3 );
    if( !prompt || !prompt->acceptsReturn( 2 ) || !state( 546, LeveEntry::Complete ) )
      return false;
    events.handleReturnEventScene( *pPlayer, leveDirector, 2, 0, 1, { 0 } );
    if( pPlayer->isOccupiedByEvent() || pPlayer->getDirectorId() || pPlayer->isDirectorInitialized() )
      return false;
    if( !enemies().empty() || quest.getSeq() != 255 || quest.getUI8AL() != 1 || !BattleLeve::showTrialGuide( *pPlayer ) )
      return false;
    pPlayer->setPos( { 55.005f, -6.f, 40.809f }, false );
    auto row = Common::Service< Data::ExdData >::ref().getRow< Excel::Quest >( bentbranch );
    std::map< uint32_t, uint32_t > items;
    auto openReward = [ & ] {
      return talk( 3 ) && pPlayer->getEvent( assignmentId ) && pPlayer->getEvent( assignmentId )->acceptsReturn( 5 );
    };
    if( !openReward() )
      return false;
    events.handleReturnEventScene( *pPlayer, assignmentId, 5, 0, 0, {} );
    if( pPlayer->isOccupiedByEvent() || !state( 546, LeveEntry::Complete ) || !openReward() )
      return false;
    const auto exp = pPlayer->getCurrentExp();
    const auto gil = pPlayer->getCurrency( Common::CurrencyType::Gil );
    events.handleYieldEventScene( *pPlayer, assignmentId, 5, 2, 1, { 537 } );
    if( journal.hasCompleted( 546 ) )
      return false;
    for( int i = 0; i < 2; ++i )
      events.handleYieldEventScene( *pPlayer, assignmentId, 5, 2, 1, { 546 } );
    events.handleReturnEventScene( *pPlayer, assignmentId, 5, 0, 0, {} );
    const auto& rules = OfflineRules::get();
    if( !journal.hasCompleted( 546 ) || journal.find( 546 ) || !pPlayer->getEvent( bentbranch ) ||
        !pPlayer->getEvent( bentbranch )->acceptsReturn( 4 ) ||
        pPlayer->getCurrentExp() != exp + OfflineRules::scale( 608, rules.leveExp ) ||
        pPlayer->getCurrency( Common::CurrencyType::Gil ) != gil + OfflineRules::scale( 188, rules.leveGil ) )
    {
      Logger::error( "Unexpected trial redemption: completed={}, EXP delta={}, gil delta={}", journal.hasCompleted( 546 ),
                     pPlayer->getCurrentExp() - exp, pPlayer->getCurrency( Common::CurrencyType::Gil ) - gil );
      return false;
    }
    events.handleReturnEventScene( *pPlayer, bentbranch, 4, Common::EVENT_SCENE_ERROR_USER_CANCEL, 0, {} );
    if( quest.getSeq() != 255 || pPlayer->getEvent( bentbranch ) || !talk( 4 ) )
      return false;
    if( !row || !Common::Service< Manager::QuestMgr >::ref().prepareQuestRewards(
          *pPlayer, 220, row->data().Reward.OptionalItem[ 0 ], items ) || items.empty() )
      return false;
    if( journal.find( 546 ) || journal.allowances != 1 )
      return false;
    Logger::info( "Bentbranch director, Tierney trial list, difficulty, pursuit, return, leve payout and parent reward passed" );
    journal.allowances = 3; // Independent repeatable list tests below.
    pPlayer->setLevel( 10 );
    quest = World::Quest();
    pPlayer->setPos( marker, false );
    if( !BattleLeve::handleCommand( *pPlayer, "!leve 537" ) || !enemies().empty() )
      return false;
    pPlayer->updateQuestsCompleted( 220 );
    BattleLeve::onQuestChanged( *pPlayer, 220, true );
    if( !assignment() || pPlayer->getEvent( assignmentId ) || journal.find( 546 ) || !journal.hasCompleted( 546 ) )
      return false;
    pPlayer->setPos( { 55.005f, -6.f, 40.809f }, false );
    if( !assignment() )
      return false;
    auto menu = pPlayer->getEvent( assignmentId );
    if( !menu || !menu->acceptsReturn( 0 ) || !menu->getSceneYieldCallback() || !pPlayer->isOccupiedByEvent() )
      return false;
    // Cancel with the native menu open. A late selection must have no effect.
    events.handleYieldEventScene( *pPlayer, assignmentId, 0, 0, 1, { 0, 0 } );
    events.handleReturnEventScene( *pPlayer, assignmentId, 0, Common::EVENT_SCENE_ERROR_USER_CANCEL, 0, {} );
    events.handleYieldEventScene( *pPlayer, assignmentId, 0, 1, 1, { 537, 0 } );
    if( menu->getSceneYieldCallback() || pPlayer->isOccupiedByEvent() || journal.allowances != 3 || journal.find( 537 ) )
      return false;
    if( !assignment() )
      return false;
    menu = pPlayer->getEvent( assignmentId );
    if( !menu || !menu->getSceneYieldCallback() )
      return false;
    const auto& request = menu->getSceneYieldCallback();
    events.handleYieldEventScene( *pPlayer, assignmentId, 0, 1, 1, { 537 } );
    auto offers = request( *pPlayer, 0, { 0 } );
    if( offers.size() != 3 || offers[ 0 ] != ( 2u << 7 ) || offers[ 2 ] != ( 537u << 16 | 538u ) )
      return false;
    events.handleYieldEventScene( *pPlayer, assignmentId, 0, 1, 1, { 546 } );
    events.handleYieldEventScene( *pPlayer, assignmentId, 1, 1, 1, { 537 } );
    events.handleYieldEventScene( *pPlayer, assignmentId, 0, 1, 0, { 537, 0 } );
    pPlayer->setLevel( 9 );
    events.handleYieldEventScene( *pPlayer, assignmentId, 0, 1, 1, { 537 } );
    pPlayer->setLevel( 10 );
    if( journal.find( 537 ) || journal.find( 546 ) || journal.allowances != 3 )
      return false;
    // The packet holds two words even when only one result is declared.
    events.handleYieldEventScene( *pPlayer, assignmentId, 0, 1, 1, { 537, 0 } );
    events.handleYieldEventScene( *pPlayer, assignmentId, 0, 1, 1, { 537, 0 } );
    if( !state( 537, LeveEntry::Accepted ) || journal.find( 537 )->seed != offers[ 1 ] || journal.allowances != 2 )
      return false;
    offers = request( *pPlayer, 0, { 0 } );
    if( offers.size() != 3 || offers[ 0 ] != ( 1u << 7 ) || offers[ 2 ] != ( 538u << 16 ) )
      return false;
    events.handleReturnEventScene( *pPlayer, assignmentId, 0, 0, 0, {} );
    if( pPlayer->isOccupiedByEvent() || pPlayer->getEvent( assignmentId ) )
      return false;
    pPlayer->setPos( marker, false );
    BattleLeve::handleCommand( *pPlayer, "!leve accept 537" );
    BattleLeve::handleJournal( *pPlayer, RETRY_GUILDLEVE, 537, 0 );
    if( !state( 537, LeveEntry::Accepted ) || journal.allowances != 2 || !enemies().empty() )
      return false;
    BattleLeve::handleJournal( *pPlayer, START_GUILDLEVE, 537, 0 );
    if( !enemies().empty() || !BattleLeve::syncDirector( *pPlayer ) || enemies().size() != 4 || journal.allowances != 2 )
      return false;
    BattleLeve::handleJournal( *pPlayer, RETIRE_GUILDLEVE, 537, 0 );
    pPlayer->setPos( { 55.005f, -6.f, 40.809f }, false );
    BattleLeve::handleCommand( *pPlayer, "!leve 537" );
    if( !state( 537, LeveEntry::Failed ) || !enemies().empty() || journal.allowances != 2 )
      return false;
    pPlayer->setPos( marker, false );
    BattleLeve::handleJournal( *pPlayer, RETRY_GUILDLEVE, 537, 0 );
    BattleLeve::handleJournal( *pPlayer, RETRY_GUILDLEVE, 537, 0 );
    if( !state( 537, LeveEntry::Accepted ) || journal.allowances != 1 )
      return false;
    BattleLeve::handleJournal( *pPlayer, CANCEL_GUILDLEVE, 537, 0 );
    BattleLeve::handleCommand( *pPlayer, "!leve 538" );
    if( !BattleLeve::syncDirector( *pPlayer ) || enemies().size() != 5 || journal.find( 537 ) || journal.allowances )
      return false;
    BattleLeve::handleCommand( *pPlayer, "!leve cancel" );
    BattleLeve::handleCommand( *pPlayer, "!leve accept 537" );
    BattleLeve::handleJournal( *pPlayer, RETRY_GUILDLEVE, 538, 0 );
    if( !enemies().empty() || journal.find( 537 ) || journal.allowances || !state( 538, LeveEntry::Failed ) )
      return false;
    pPlayer->setPos( { 55.005f, -6.f, 40.809f }, false );
    if( !assignment() )
      return false;
    events.handleYieldEventScene( *pPlayer, assignmentId, 0, 0, 1, { 0 } );
    events.handleYieldEventScene( *pPlayer, assignmentId, 0, 1, 1, { 537 } );
    events.handleReturnEventScene( *pPlayer, assignmentId, 0, 0, 0, {} );
    if( journal.find( 537 ) || journal.allowances || pPlayer->isOccupiedByEvent() )
      return false;
    // Both hunts can be taken from a single list, including after switching
    // tabs. Check a full journal before freeing space and retrying Accept.
    journal.slots.fill( {} );
    journal.allowances = 2;
    if( !assignment() )
      return false;
    menu = pPlayer->getEvent( assignmentId );
    if( !menu || !menu->getSceneYieldCallback() )
      return false;
    const auto& select = menu->getSceneYieldCallback();
    select( *pPlayer, 0, { 0 } );
    const std::vector< uint32_t > emptyPage{ 0x01000000, 0 };
    if( select( *pPlayer, 0, { 0x01000000 } ) != emptyPage )
      return false;
    for( uint16_t i = 0; i < journal.slots.size(); ++i )
      journal.slots[ i ].id = i + 1;
    const std::vector< uint32_t > rejected{ 538, 0 };
    if( select( *pPlayer, 1, { 538 } ) != rejected || journal.allowances != 2 )
      return false;
    journal.slots.fill( {} );
    for( uint32_t id : { 538u, 537u } )
    {
      const std::vector< uint32_t > accepted{ id, 1 };
      if( select( *pPlayer, 1, { id } ) != accepted || !state( id, LeveEntry::Accepted ) )
        return false;
    }
    events.handleReturnEventScene( *pPlayer, assignmentId, 0, 0, 0, {} );
    if( journal.allowances || pPlayer->isOccupiedByEvent() || !enemies().empty() )
      return false;
    Logger::info( "Tierney native list, acceptance, cancellation and repeated selection checks passed" );
    // Other regional trial quests enroll directly. Rebuilding the journal
    // must restore the entry and the correct turn-in state without charging.
    for( const auto& [ parent, leve ] : std::initializer_list< std::pair< uint32_t, uint16_t > >{
           { 65757, 573 }, { 65979, 596 }, { 65980, 622 }, { 65550, 635 }, { 65551, 648 },
           { 65552, 642 }, { 65553, 655 }, { 65554, 661 } } )
    {
      const auto questId = static_cast< uint16_t >( parent );
      quest = World::Quest( questId, 1, 0 );
      BattleLeve::onQuestChanged( *pPlayer, questId, false );
      if( !state( leve, LeveEntry::Accepted ) || journal.allowances )
        return false;
      journal.slots.fill( {} );
      BattleLeve::sendJournal( *pPlayer );
      if( !state( leve, LeveEntry::Accepted ) || journal.allowances )
        return false;
      quest.setSeq( 255 );
      BattleLeve::onQuestChanged( *pPlayer, questId, false );
      if( !state( leve, LeveEntry::Complete ) )
        return false;
      quest = World::Quest();
      BattleLeve::onQuestChanged( *pPlayer, questId, true );
      if( journal.find( leve ) || !journal.hasCompleted( leve ) )
        return false;
    }
    Logger::info( "Eight regional leve trials passed journal acceptance, restoration and turn-in checks" );
    auto checkGuide = []( int line ) {
      Logger::error( "Guide leve failed at line {}", line );
      return false;
    };
    auto& territories = Common::Service< Manager::TerritoryMgr >::ref();
    auto coast = territories.getTerritoryByTypeId( 137 );
    if( !coast )
      coast = territories.createTerritoryInstance( 137 );
    if( !coast )
      return checkGuide( __LINE__ );
    pPlayer->setTerritoryId( coast->getGuId() );
    pPlayer->setTerritoryTypeId( 137 );
    pPlayer->setLevel( 30 );
    pPlayer->setHp( 100 );
    pPlayer->updateQuestsCompleted( 66232 );
    pPlayer->setPos( { 453.79248f, 17.68826f, 470.4469f }, false );
    journal.allowances = 2;
    constexpr uint32_t costaMenu = 393236;
    constexpr uint32_t levemete = 3999029;
    auto visit = [ & ]( uint16_t scene ) {
      events.eventStart( *pPlayer, levemete, costaMenu, Event::EventHandler::Talk, 0, 0 );
      if( !scripts.onTalk( *pPlayer, levemete, costaMenu ) )
        return false;
      auto event = pPlayer->getEvent( costaMenu );
      return event && event->acceptsReturn( scene ) && event->getSceneYieldCallback();
    };
    if( !visit( 0 ) )
      return checkGuide( __LINE__ );
    events.handleYieldEventScene( *pPlayer, costaMenu, 0, 0, 1, { 0 } );
    events.handleYieldEventScene( *pPlayer, costaMenu, 0, 1, 1, { 628 } );
    events.handleReturnEventScene( *pPlayer, costaMenu, 0, 0, 0, {} );
    if( !state( 628, LeveEntry::Accepted ) || journal.allowances != 1 )
      return checkGuide( __LINE__ );
    pPlayer->setPos( { 393.774f, 20.6779f, 441.225f }, false );
    auto owned = [ & ]( uint32_t layout ) {
      return coast->getActiveBNpcByLayoutIdAndTriggerOwner( layout, pPlayer->getId() );
    };
    BattleLeve::handleJournal( *pPlayer, START_GUILDLEVE, 628, 4 );
    if( owned( 4167322 ) || !BattleLeve::syncDirector( *pPlayer ) || !owned( 4167322 ) )
      return checkGuide( __LINE__ );
    BattleLeve::handleJournal( *pPlayer, RETIRE_GUILDLEVE, 628, 0 );
    if( !state( 628, LeveEntry::Failed ) || owned( 4167322 ) || owned( 4180070 ) )
      return checkGuide( __LINE__ );
    BattleLeve::handleJournal( *pPlayer, RETRY_GUILDLEVE, 628, 0 );
    BattleLeve::handleJournal( *pPlayer, START_GUILDLEVE, 628, 4 );
    if( journal.allowances || !state( 628, LeveEntry::Active ) || !BattleLeve::syncDirector( *pPlayer ) )
      return checkGuide( __LINE__ );
    auto calf = owned( 4167322 );
    auto wanted = owned( 4180070 );
    if( !calf || !wanted || calf->getLevel() != 28 || wanted->getLevel() != 34 ||
        calf->getBNpcNameId() != 1061 || wanted->getBNpcNameId() != 1053 )
      return checkGuide( __LINE__ );
    BattleLeve::credit( *pPlayer, *wanted );
    pPlayer->setPos( calf->getPos() + Common::Vector3{ 21.f, 0.f, 0.f }, false );
    if( scripts.onEmote( *pPlayer, calf->getId(), leveDirector, 8 ) )
      return checkGuide( __LINE__ );
    pPlayer->setPos( calf->getPos() + Common::Vector3{ 6.f, 0.f, 0.f }, false );
    if( scripts.onEmote( *pPlayer, wanted->getId(), leveDirector, 8 ) ||
        scripts.onEmote( *pPlayer, calf->getId(), leveDirector, 7 ) ||
        !scripts.onEmote( *pPlayer, calf->getId(), leveDirector, 8 ) ||
        !calf->getController()->getPath().m_active || !scripts.onEmote( *pPlayer, calf->getId(), leveDirector, 8 ) )
      return checkGuide( __LINE__ );

    const auto from = calf->getPos();
    auto tick = Common::Util::getTimeMs();
    for( int i = 0; i < 80 && calf->getController()->getPath().m_active; ++i )
    {
      if( auto nav = coast->getNaviProvider() )
        nav->update( 0.1f );
      tick += 100;
      calf->update( tick );
    }
    if( Common::Util::distance( from, calf->getPos() ) < 1.f || calf->getController()->getPath().m_active )
      return checkGuide( __LINE__ );

    // Move the fixture to each checkpoint to check wave selection independently of pathfinding.
    for( auto [ layout, count ] : std::initializer_list< std::pair< uint32_t, int > >{
           { 4167327, 2 }, { 4167330, 2 }, { 4167332, 1 }, { 4167335, 1 }, { 4167336, 0 } } )
    {
      auto point = Common::Service< Data::ExdData >::ref().getRow< Excel::Level >( layout );
      if( !point )
        return checkGuide( __LINE__ );
      const auto& location = point->data();
      pPlayer->setPos( { location.TransX, location.TransY, location.TransZ }, false );
      calf->setPos( pPlayer->getPos(), false );
      tick += 20000;
      BattleLeve::update( *pPlayer, tick );
      BattleLeve::update( *pPlayer, tick );
      for( const auto& [ id, npc ] : coast->getBNpcs() )
        if( npc->getTriggerOwnerId() == pPlayer->getId() && npc->getLayoutId() == layout )
          --count;
      if( count || !state( 628, LeveEntry::Active ) )
        return checkGuide( __LINE__ );
    }
    BattleLeve::update( *pPlayer, tick + 4999 );
    if( !state( 628, LeveEntry::Active ) )
      return checkGuide( __LINE__ );
    BattleLeve::update( *pPlayer, tick + 5000 );
    BattleLeve::update( *pPlayer, tick + 5100 );
    if( !state( 628, LeveEntry::Complete ) || !pPlayer->getEvent( leveDirector ) || journal.hasCompleted( 628 ) )
      return checkGuide( __LINE__ );
    pPlayer->setConnected( true );
    events.handleReturnEventScene( *pPlayer, leveDirector, 2, 0, 1, { 1 } );
    auto& warps = Common::Service< Manager::WarpMgr >::ref();
    auto& tasks = Common::Service< Manager::TaskMgr >::ref();
    tasks.update( Common::Util::getTimeMs() );
    tasks.update( Common::Util::getTimeMs() + 1200 );
    if( !pPlayer->getEvent( leveDirector ) || !pPlayer->getDirectorId() ||
        !warps.acknowledgeWarp( *pPlayer ) || !warps.finishWarp( *pPlayer ) ||
        pPlayer->isOccupiedByEvent() || pPlayer->getDirectorId() || owned( 4167322 ) || owned( 4180070 ) )
      return checkGuide( __LINE__ );
    BattleLeve::sendJournal( *pPlayer );
    if( !visit( 5 ) )
      return checkGuide( __LINE__ );
    auto claim = pPlayer->getEvent( costaMenu )->getSceneYieldCallback();
    const std::vector< uint32_t > paid{ 628, 1 }, denied{ 628, 0 };
    if( claim( *pPlayer, 2, { 628 } ) != paid || claim( *pPlayer, 2, { 628 } ) != denied ||
        journal.find( 628 ) || !journal.hasCompleted( 628 ) )
      return checkGuide( __LINE__ );
    events.handleReturnEventScene( *pPlayer, costaMenu, 5, 0, 0, {} );
    Logger::info( "Clearing Steer retry, Beckon, ambushes, return warp and single payout passed" );
    // Exercise every regional Guide definition against real 3.3 sheet rows.
    struct GuideTrial
    {
      uint16_t territory, leve;
      uint32_t quest, start, end;
    };
    for( const GuideTrial row : { GuideTrial{ 152, 573, 65757, 3872157, 3872164 },
                                 GuideTrial{ 138, 580, 66230, 4165437, 4165443 },
                                 GuideTrial{ 145, 588, 66224, 4085024, 4085046 } } )
    {
      auto area = territories.getTerritoryByTypeId( row.territory );
      if( !area )
        area = territories.createTerritoryInstance( row.territory );
      auto& exd = Common::Service< Data::ExdData >::ref();
      auto start = exd.getRow< Excel::Level >( row.start );
      auto end = exd.getRow< Excel::Level >( row.end );
      if( !area || !start || !end )
        return checkGuide( __LINE__ );
      pPlayer->setTerritoryId( area->getGuId() );
      pPlayer->setTerritoryTypeId( row.territory );
      pPlayer->setPos( { start->data().TransX, start->data().TransY, start->data().TransZ }, false );
      auto questId = static_cast< uint16_t >( row.quest );
      quest = World::Quest( questId, 1, 0 );
      BattleLeve::onQuestChanged( *pPlayer, questId, false );
      BattleLeve::handleJournal( *pPlayer, START_GUILDLEVE, row.leve, 0 );
      if( !BattleLeve::syncDirector( *pPlayer ) )
        return checkGuide( __LINE__ );
      auto escort = area->getActiveBNpcByLayoutIdAndTriggerOwner( row.start, pPlayer->getId() );
      if( !escort || !scripts.onEmote( *pPlayer, escort->getId(), leveDirector, 8 ) )
        return checkGuide( __LINE__ );
      pPlayer->setPos( { end->data().TransX, end->data().TransY, end->data().TransZ }, false );
      escort->setPos( pPlayer->getPos(), false );
      tick = Common::Util::getTimeMs();
      BattleLeve::update( *pPlayer, tick );
      BattleLeve::update( *pPlayer, tick + 5000 );
      BattleLeve::update( *pPlayer, tick + 5100 );
      if( !state( row.leve, LeveEntry::Complete ) || quest.getSeq() != 255 || !pPlayer->getEvent( leveDirector ) )
        return checkGuide( __LINE__ );
      BattleLeve::update( *pPlayer, tick + 36000 );
      if( pPlayer->getDirectorId() || pPlayer->isOccupiedByEvent() ||
          area->getActiveBNpcByLayoutIdAndTriggerOwner( row.start, pPlayer->getId() ) )
        return checkGuide( __LINE__ );
      quest = World::Quest();
      BattleLeve::onQuestChanged( *pPlayer, questId, true );
    }
    Logger::info( "Hawthorne, Aleport and Camp Drybone Guide trials and return timeouts passed" );
    Logger::info( "Leve journal, allowance refresh, trial recovery, native commands and repeatable costs passed" );
    return true;
  }

  static bool testSastashaQuest( uint32_t id )
  {
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    auto& territories = Common::Service< Manager::TerritoryMgr >::ref();
    auto& maps = Common::Service< Manager::MapMgr >::ref();
    auto pPlayer = Entity::make_Player();
    pPlayer->setId( 0x1000000a );
    pPlayer->setClassJob( Common::ClassJob::Lancer );
    pPlayer->setLevel( 15 );
    pPlayer->updateQuestsCompleted( 66210 );
    auto& progress = pPlayer->getDutyProgress();
    const bool current = id == 65781;
    const auto baderon = 1673081u;
    auto failed = [ & ]( int line ) {
      Logger::error( "Sastasha quest {} failed at line {}", id, line );
      return false;
    };
    auto enter = [ & ]( uint16_t type ) {
      auto pArea = territories.getTerritoryByTypeId( type );
      if( !pArea )
        return failed( __LINE__ );
      pPlayer->setTerritoryTypeId( type );
      pPlayer->setTerritoryId( pArea->getGuId() );
      return true;
    };
    auto offered = [ & ]( uint32_t eventId ) {
      auto markers = maps.getMarkers( *pPlayer, Manager::MapMgr::Quest );
      return std::any_of( markers.begin(), markers.end(), [ & ]( const auto& marker ) {
        return marker.handlerId == eventId && marker.layoutId == baderon;
      } );
    };
    auto talk = [ & ]( uint32_t layout, uint16_t scene, uint32_t answer = 0, uint8_t error = 0 ) {
      events.eventStart( *pPlayer, layout, id, Event::EventHandler::Talk, 0, 0 );
      if( !scripts.onTalk( *pPlayer, layout, id ) )
        return failed( __LINE__ );
      const auto pEvent = pPlayer->getEvent( id );
      if( !pEvent || !pEvent->acceptsReturn( scene ) )
        return failed( __LINE__ );
      events.handleReturnEventScene( *pPlayer, id, scene, error, 1, { answer } );
      return true;
    };

    // Both Pirates rows hide the offer on the map. The follow-up has a visible offer.
    if( !enter( 128 ) || offered( 66212 ) )
      return failed( __LINE__ );
    if( !talk( baderon, 0 ) || pPlayer->hasQuest( id ) ||
        !talk( baderon, 0, 1 ) || !pPlayer->getEvent( id ) || !pPlayer->getEvent( id )->acceptsReturn( 1 ) )
      return failed( __LINE__ );

    // Keep the quest in memory so the acceptance callback does not insert a test character's quest.
    auto& quest = pPlayer->getQuestByIndex( 0 );
    quest = Quest( static_cast< uint16_t >( id ), 0, 0 );
    events.handleReturnEventScene( *pPlayer, id, 1, 0, 0, {} );
    if( quest.getSeq() != 1 || !enter( 129 ) || !talk( 4203677, 2 ) || quest.getSeq() != 2 || !enter( 138 ) )
      return failed( __LINE__ );
    if( current && ( !talk( 6238941, 3, 0, Common::EVENT_SCENE_ERROR_USER_CANCEL ) || quest.getSeq() != 2 ||
                     !talk( 6238941, 3 ) || quest.getSeq() != 3 || !talk( 6238941, 6 ) ) )
      return failed( __LINE__ );

    DutyProgress restored;
    restored.restore( *pPlayer );
    if( restored.isUnlocked( 4 ) || progress.isUnlocked( 4 ) || !talk( 4082876, current ? 7 : 4 ) ||
        !talk( 4082815, current ? 5 : 3 ) || quest.getSeq() != ( current ? 4 : 3 ) || !progress.isUnlocked( 4 ) ||
        !talk( 4082815, current ? 20 : 17 ) || !talk( 4082876, current ? 14 : 11 ) )
      return failed( __LINE__ );
    restored.restore( *pPlayer );
    if( !restored.isUnlocked( 4 ) || !progress.complete( *pPlayer, 4 ) || quest.getSeq() != 255 ||
        !enter( 128 ) || !talk( baderon, current ? 21 : 18 ) || quest.getSeq() != 255 || offered( 66212 ) )
      return failed( __LINE__ );

    quest = Quest();
    pPlayer->updateQuestsCompleted( id );
    if( !offered( 66212 ) )
      return failed( __LINE__ );

    const uint32_t alternate = current ? 66211 : 65781;
    events.eventStart( *pPlayer, baderon, alternate, Event::EventHandler::Talk, 0, 0 );
    if( !scripts.onTalk( *pPlayer, baderon, alternate ) )
      return failed( __LINE__ );
    if( auto pEvent = pPlayer->getEvent( alternate ); pEvent && pEvent->hasPlayedScene() )
      return failed( __LINE__ );
    events.checkEvent( *pPlayer, alternate );
    recordCoverage( id, Coverage::Interaction );
    return true;
  }

  static bool testQuestFadeReturns()
  {
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    auto& tasks = Common::Service< Manager::TaskMgr >::ref();
    auto& warps = Common::Service< Manager::WarpMgr >::ref();
    const Common::Vector3 position{ 7.f, 1.f, -3.f };
    struct Return
    {
      uint32_t id;
      uint16_t territory;
      uint8_t sequence, next;
      uint32_t actor; // Zero denotes an automatic territory scene.
      uint16_t scene;
      bool restore;
    };
    for( const auto& row : {
      Return{ 65981, 148, 2, 3, 0, 5, true },          // Chasing Shadows
      Return{ 65983, 148, 3, 255, 0, 20, true },       // To Guard a Guardian
      Return{ 66055, 130, 3, 255, 0, 7, true },        // Lady of the Vortex
      Return{ 66055, 130, 3, 255, 1006730, 7, true },  // Alternate talk trigger
      Return{ 66055, 331, 1, 2, 1007690, 3, false },   // Ordinary dialogue
      Return{ 66572, 140, 5, 255, 0, 13, true },       // Operation Archon
      Return{ 66060, 212, 3, 255, 0, 12, true },       // The Ultimate Weapon
      Return{ 66858, 180, 4, 5, 1005960, 26, true }    // No-good Zo Ga's Ambition
    } )
    {
      auto player = Entity::make_Player();
      player->setId( 0x1000000b );
      player->setTerritoryTypeId( row.territory );
      player->setTerritoryId( 10001 );
      player->setConnected( true );
      player->setPos( position, false );
      player->setRot( 0.75f );
      auto& quest = player->getQuestByIndex( 0 );
      quest = Quest( row.id - 65536, row.sequence, 0 );
      auto script = scripts.getNativeScriptHandler().getScript< ScriptAPI::QuestScript >( row.id );
      if( !script )
        return false;
      for( auto result : { Common::EVENT_SCENE_ERROR_USER_CANCEL, Common::EVENT_SCENE_SUCCESS } )
      {
        events.eventStart( *player, row.actor, row.id, row.actor ? Event::EventHandler::Talk :
                           Event::EventHandler::EnterTerritory, 0, 0 );
        if( row.actor )
          script->onTalk( quest, *player, row.actor );
        else
          script->onEnterTerritory( quest, *player, 0, 0 );
        if( !player->getEvent( row.id ) || !player->getEvent( row.id )->acceptsReturn( row.scene ) )
          return false;
        events.handleReturnEventScene( *player, row.id, row.scene, result, 0, {} );
        tasks.update( Common::Util::getTimeMs() );
        tasks.update( Common::Util::getTimeMs() + 1100 );
        const bool success = result == Common::EVENT_SCENE_SUCCESS;
        const bool expected = success && row.restore;
        if( player->getEventCount() || player->isOccupiedByEvent() ||
            quest.getSeq() != ( success ? row.next : row.sequence ) ||
            warps.acknowledgeWarp( *player ) != expected || ( expected && !warps.finishWarp( *player ) ) ||
            player->getTerritoryTypeId() != row.territory || player->getRot() != 0.75f ||
            Common::Util::distance( player->getPos(), position ) > 0.01f )
        {
          Logger::error( "Quest {} scene {} fade return failed, result {}", row.id, row.scene, static_cast< int >( result ) );
          return false;
        }
      }
    }
    Logger::info( "ARR quest fade returns, cancellation, ordinary dialogue and alternate triggers passed" );
    return true;
  }

  bool testStoryLayerSets()
  {
    if( !testQuestFadeReturns() )
      return false;
    using namespace Network::Packets::WorldPackets::Server;
    static_assert( offsetof( FFXIVIpcInitZone, LayerSetId ) == 0x08 );
    static_assert( offsetof( FFXIVIpcWarp, LayerSet ) == 0x04 );
    auto sands = std::make_shared< Sapphire::Territory >( 212, 10001, "w1e6", "The Waking Sands" );
    auto player = Entity::make_Player();
    player->setId( 0x1000000a );
    player->setTerritoryTypeId( sands->getTerritoryTypeId() );
    player->setTerritoryId( sands->getGuId() );
    player->setConnected( true );
    auto& quest = player->getQuestByIndex( 0 );
    const auto solar = Common::Service< InstanceObjectCache >::ref().getPopRangeInfo( 4148347 );
    if( !solar || solar->m_territoryTypeId != 212 )
      return false;
    const auto enter = [ & ]( uint32_t expected ) {
      InitZonePacket packet( *player, *sands );
      auto warp = makeSelfWarp( *player, Common::WARP_TYPE_NORMAL, solar->m_pos, solar->m_rotation );
      return packet.data().TerritoryType == 212 && packet.data().LayerSetId == expected &&
             warp->data().LayerSet == expected && warp->data().Type == Common::WARP_TYPE_NORMAL &&
             packet.data().LayoutId == 0 && packet.data().Flag == ( player->isLogin() ? 1 : 0 );
    };
    const auto layer = [ & ]( uint16_t territory ) {
      return QuestRequirements::storyLayerSet( *player, territory );
    };
    // The third starting quest is sufficient. The same territory object can
    // send different layouts to characters at different points in the story.
    player->setIsLogin( true );
    quest = Quest( 66130 - 65536, 1, 0 );
    if( !enter( 90338 ) || layer( 395 ) || layer( 427 ) || layer( 433 ) )
      return false;
    player->updateQuestsCompleted( 66130 );
    player->setIsLogin( false );
    quest = Quest( 66045 - 65536, 2, 0 );
    if( !enter( 90338 ) || layer( 395 ) != 105004 || layer( 427 ) != 119867 || layer( 433 ) != 119935 )
      return false;
    // ManFst206 finishes The Scions of the Seventh Dawn before moving
    // the player into the Solar. No new InitZone follows this warp.
    player->updateQuestsCompleted( 66045 );
    quest = Quest();
    auto& warps = Common::Service< Manager::WarpMgr >::ref();
    auto& tasks = Common::Service< Manager::TaskMgr >::ref();
    warps.requestPopRange( *player, Common::WARP_TYPE_NORMAL, 4148347 );
    tasks.update( Common::Util::getTimeMs() );
    tasks.update( Common::Util::getTimeMs() + 1100 );
    if( Common::Util::distance( player->getPos(), solar->m_pos ) > 0.01f ||
        !warps.acknowledgeWarp( *player ) || !warps.finishWarp( *player ) || !enter( 90338 ) ||
        makeWarp( player->getId(), Common::WARP_TYPE_NORMAL, solar->m_pos, solar->m_rotation )->data().LayerSet )
      return false;
    quest = Quest( 66046 - 65536, 1, 0 );
    if( !enter( 90339 ) )
      return false;
    player->updateQuestsCompleted( 66046 );
    quest = Quest();
    if( !enter( 90339 ) )
      return false;

    // A Hero in the Making skips the client fade-in after Minfilia's cutscene.
    player->updateQuestsCompleted( 65879 );
    constexpr uint32_t hero = 66047;
    constexpr uint32_t minfilia = 4170055; // Solar layout for ENpc 1005116
    quest = Quest( hero - 65536, 0, 0 );
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    const auto position = solar->m_pos + Common::Vector3{ 1.f, 0.f, 0.5f };
    player->setPos( position, false );
    player->setRot( 0.5f );
    for( auto result : { Common::EVENT_SCENE_ERROR_USER_CANCEL, Common::EVENT_SCENE_SUCCESS } )
    {
      events.eventStart( *player, minfilia, hero, Event::EventHandler::Talk, 0, 0 );
      if( !scripts.onTalk( *player, minfilia, hero ) || !player->getEvent( hero ) ||
          !player->getEvent( hero )->acceptsReturn( 0 ) )
        return false;
      events.handleReturnEventScene( *player, hero, 0, Common::EVENT_SCENE_SUCCESS, 1, { 1 } );
      if( !player->getEvent( hero ) || !player->getEvent( hero )->acceptsReturn( 1 ) )
        return false;
      events.handleReturnEventScene( *player, hero, 1, result, 0, {} );
      tasks.update( Common::Util::getTimeMs() );
      tasks.update( Common::Util::getTimeMs() + 1100 );
      const bool accepted = result == Common::EVENT_SCENE_SUCCESS;
      if( player->getEventCount() || player->isOccupiedByEvent() || quest.getSeq() != ( accepted ? 1 : 0 ) ||
          warps.acknowledgeWarp( *player ) != accepted || ( accepted && !warps.finishWarp( *player ) ) ||
          Common::Util::distance( player->getPos(), position ) > 0.01f || player->getRot() != 0.5f ||
          !enter( accepted ? 90340 : 90339 ) )
        return false;
    }
    Logger::info( "A Hero in the Making cancellation, acceptance and Solar return warp passed" );
    player->updateQuestsCompleted( hero );
    quest = Quest();
    player->updateQuestsCompleted( 66218 );
    quest = Quest( 66282 - 65536, 2, 0 );
    if( !enter( 90341 ) )
      return false;
    quest.setSeq( 3 );
    if( !enter( 90343 ) )
      return false;
    quest = Quest();
    if( !enter( 90341 ) )
      return false;
    // Reclamation's last scene ends on black. A warp sent during the movie
    // finishes too early to restore the screen or apply the completion layer.
    constexpr uint32_t reclamation = 66056;
    constexpr uint32_t alphinaud = 1007630;
    constexpr uint32_t choice = 3645;
    auto item = Common::Service< Data::ExdData >::ref().getRow< Excel::Item >( choice );
    auto script = scripts.getNativeScriptHandler().getScript< ScriptAPI::QuestScript >( reclamation );
    if( !script || !item )
      return false;
    const auto armory = static_cast< Common::InventoryType >( Manager::ItemMgr::getCharaEquipSlotCategoryToArmoryId( item->data().Slot ) );
    player->setClassJob( Common::ClassJob::Lancer );
    player->setLevel( 46 );
    player->initInventory();
    quest = Quest( reclamation - 65536, 255, 0 );
    const auto advanceWarp = [&] {
      tasks.update( Common::Util::getTimeMs() );
      tasks.update( Common::Util::getTimeMs() + 1100 );
    };
    for( auto result : { Common::EVENT_SCENE_ERROR_USER_CANCEL, Common::EVENT_SCENE_SUCCESS } )
    {
      events.eventStart( *player, alphinaud, reclamation, Event::EventHandler::Talk, 0, 0 );
      script->onTalk( quest, *player, alphinaud );
      if( !player->getEvent( reclamation ) || !player->getEvent( reclamation )->acceptsReturn( 3 ) )
        return false;
      events.handleReturnEventScene( *player, reclamation, 3, Common::EVENT_SCENE_SUCCESS, 2, { 1, choice } );
      advanceWarp();
      if( !player->getEvent( reclamation ) || !player->getEvent( reclamation )->acceptsReturn( 4 ) ||
          warps.acknowledgeWarp( *player ) || Common::Util::distance( player->getPos(), position ) > 0.01f )
      {
        Logger::error( "Reclamation moved the player before the Solar cutscene ended" );
        return false;
      }
      events.handleReturnEventScene( *player, reclamation, 4, result, 1, { 0 } );
      advanceWarp();
      const bool completed = result == Common::EVENT_SCENE_SUCCESS;
      Inventory::InventoryContainerPair location;
      const bool rewarded = player->findFirstItemWithId( choice, location ) ||
                            ( armory && player->findFirstItemWithId( choice, location, { armory } ) );
      if( rewarded != completed )
      {
        Logger::error( "Reclamation lost the selected reward or granted it on cancellation" );
        return false;
      }
      if( player->getEventCount() || player->isOccupiedByEvent() || player->isQuestCompleted( reclamation ) != completed ||
          player->hasQuest( reclamation ) == completed || warps.acknowledgeWarp( *player ) != completed ||
          ( completed && !warps.finishWarp( *player ) ) )
        return false;
    }
    if( !enter( 92220 ) || Common::Util::distance( player->getPos(), solar->m_pos ) > 0.01f )
      return false;
    Logger::info( "Reclamation cancellation, cutscene completion and Solar return warp passed" );
    player->updateQuestsCompleted( 66514 );
    if( !enter( 92219 ) )
      return false;
    quest = Quest( 66060 - 65536, 255, 0 );
    if( !enter( 92223 ) )
      return false;
    player->updateQuestsCompleted( 66060 );
    quest = Quest( 67137 - 65536, 4, 0 );
    if( !enter( 92224 ) )
      return false;
    quest.setSeq( 5 );
    if( !enter( 115133 ) || layer( 395 ) != 105004 )
      return false;
    player->updateQuestsCompleted( 67137 );
    quest = Quest( 67166 - 65536, 2, 0 );
    if( !enter( 96536 ) || layer( 133 ) )
      return false;
    player->setTerritoryTypeId( 133 );
    if( makeSelfWarp( *player, Common::WARP_TYPE_TELEPO, player->getPos(), player->getRot() )->data().LayerSet )
      return false;
    player->setTerritoryTypeId( 212 );

    // The Rising Stones spans three Story rows. Later rows can override
    // earlier ones even when their sequence numbers or layer IDs are lower.
    quest = Quest( 66993 - 65536, 9, 0 );
    if( layer( 351 ) != 100184 )
      return false;
    quest.setSeq( 10 );
    if( layer( 351 ) != 100813 )
      return false;
    player->updateQuestsCompleted( 65956 );
    quest = Quest( 67168 - 65536, 1, 0 );
    if( layer( 351 ) != 115170 )
      return false;
    player->updateQuestsCompleted( 67168 );
    player->updateQuestsCompleted( 67783 );
    player->updateQuestsCompleted( 65964 );
    player->updateQuestsCompleted( 67689 );
    quest = Quest( 67692 - 65536, 1, 0 );
    if( layer( 351 ) != 121503 || layer( 395 ) != 110432 || layer( 427 ) != 119868 || layer( 433 ) != 119936 )
      return false;
    auto other = Entity::make_Player();
    other->updateQuestsCompleted( 65575 );
    return InitZonePacket( *other, *sands ).data().LayerSetId == 90338 && enter( 115133 );
  }

  static bool testPrivateTerritoryLogin()
  {
    constexpr uint32_t lotusStand = 205;
    auto& mgr = Common::Service< Manager::TerritoryMgr >::ref();
    auto pCity = mgr.getTerritoryByTypeId( 133 );
    if( !pCity || !mgr.isPrivateTerritory( lotusStand ) || mgr.getTerritoryByTypeId( lotusStand ) )
      return false;

    auto pPlayer = Entity::make_Player();
    pPlayer->setId( 0x10000009 );
    pPlayer->setClassJob( Common::ClassJob::Lancer );
    pPlayer->setLevel( 15 );
    pPlayer->setLookAt( Common::CharaLook::Tribe, 1 );
    pPlayer->initInventory();
    pPlayer->setTerritoryTypeId( pCity->getTerritoryTypeId() );
    pPlayer->setTerritoryId( pCity->getGuId() );
    pPlayer->updatePrevTerritory();

    // After a restart the saved runtime ID can belong to a different area.
    const Common::Vector3 position{ 4.1f, -1.86f, 1.65f };
    pPlayer->setTerritoryTypeId( lotusStand );
    pPlayer->setPos( position, false );
    pPlayer->setRot( 2.73f );
    pPlayer->setIsLogin( true );
    pPlayer->setConnected( true );
    if( !mgr.joinWorld( *pPlayer ) )
      return false;

    auto pZone = mgr.getLinkedInstance( pPlayer->getId() );
    if( !pZone || pZone->getTerritoryTypeId() != lotusStand || pZone->getPlayer( pPlayer->getId() ) != pPlayer ||
        pPlayer->getTerritoryId() != pZone->getGuId() || pPlayer->getPrevTerritoryId() != pCity->getGuId() ||
        Common::Util::distance( position, pPlayer->getPos() ) > 0.f || pPlayer->getRot() != 2.73f ||
        mgr.findOrCreateTerritoryByTypeId( lotusStand ) != pZone )
      return false;

    // Login has no pending WarpInfo. SetLanguage marks the character ready for
    // visibility before the client acknowledges FINISH_LOADING.
    using Flag = Common::PlayerCondition;
    if( pPlayer->isLoadingComplete() || !pPlayer->hasCondition( Flag::BetweenAreas ) )
      return false;
    pZone->onFinishLoading( *pPlayer );
    pPlayer->setLoadingComplete( true );
    auto& warps = Common::Service< Manager::WarpMgr >::ref();
    warps.finishWarp( *pPlayer );
    pPlayer->setIsLogin( false );
    Network::Packets::WorldPackets::Server::ConditionPacket snapshot( *pPlayer );
    if( pPlayer->hasCondition( Flag::BetweenAreas ) || ( snapshot.data().conditionFlags[ 4 ] & 0x20 ) )
    {
      Logger::error( "FINISH_LOADING left condition 37 set after SetLanguage during login" );
      return false;
    }

    const auto generation = pPlayer->getImpactGeneration();
    // Superseded tasks and early reports must not move or release the player.
    pPlayer->setCondition( Flag::BetweenAreas );
    const auto landing = position + Common::Vector3{ 1.f, 0.f, 2.f };
    warps.requestWarp( *pPlayer, Common::WARP_TYPE_NORMAL_POS, position, 0.f );
    warps.requestWarp( *pPlayer, Common::WARP_TYPE_TELEPO, landing, 1.5f );
    if( warps.acknowledgeWarp( *pPlayer ) || warps.finishWarp( *pPlayer ) || !pPlayer->hasCondition( Flag::BetweenAreas ) )
      return false;
    auto& tasks = Common::Service< Manager::TaskMgr >::ref();
    tasks.update( Common::Util::getTimeMs() );
    tasks.update( Common::Util::getTimeMs() + 1100 );
    if( pPlayer->getImpactGeneration() != generation + 1 ||
        Common::Util::distance( pPlayer->getPos(), landing ) > 0.01f || pPlayer->getRot() != 1.5f ||
        !warps.acknowledgeWarp( *pPlayer ) || warps.acknowledgeWarp( *pPlayer ) ||
        !pPlayer->hasCondition( Flag::BetweenAreas ) || !warps.finishWarp( *pPlayer ) ||
        pPlayer->hasCondition( Flag::BetweenAreas ) || warps.finishWarp( *pPlayer ) )
      return false;
    warps.requestWarp( *pPlayer, Common::WARP_TYPE_NORMAL_POS, position, 0.f );
    warps.cancelWarp( *pPlayer );
    tasks.update( Common::Util::getTimeMs() );
    tasks.update( Common::Util::getTimeMs() + 1100 );
    if( pPlayer->getImpactGeneration() != generation + 1 ||
        Common::Util::distance( pPlayer->getPos(), landing ) > 0.01f || warps.finishWarp( *pPlayer ) )
      return false;
    Logger::info( "Local warp acknowledgement, rotation, cancellation and repeated loading reports passed" );
    pZone->removeActor( pPlayer );
    return mgr.removeTerritoryInstance( pZone->getGuId() );
  }

  static bool testEarlyCityTalk()
  {
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    auto player = Entity::make_Player();
    player->setId( 0x1000000a );
    player->setClassJob( Common::ClassJob::Gladiator );
    player->setLevel( 1 );
    player->setConnected( true );
    auto talk = [&]( uint32_t layout, uint32_t handler, uint32_t expected, uint16_t scene ) {
      auto npc = Common::Service< Data::ExdData >::ref().getRow< Excel::Level >( layout );
      if( !npc )
        return false;
      const auto& row = npc->data();
      auto zone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByTypeId( row.TerritoryType );
      if( !zone )
        return false;
      player->setTerritoryTypeId( row.TerritoryType );
      player->setTerritoryId( zone->getGuId() );
      player->setPos( { row.TransX, row.TransY, row.TransZ }, false );
      events.eventStart( *player, layout, handler, Event::EventHandler::Talk, 0, 0 );
      if( !scripts.onTalk( *player, layout, handler ) )
        return false;
      events.checkEvent( *player, handler );
      auto event = player->getEvent( expected );
      if( !event || event->getActorId() != layout || !event->acceptsReturn( scene ) )
        return false;
      events.handleReturnEventScene( *player, expected, scene, 0, 1, { 0 } );
      return !player->getEventCount() && !player->isOccupiedByEvent() && player->getTerritoryId() == zone->getGuId();
    };
    if( !talk( 4665779, 131162, 591264, 0 ) || player->isQuestCompleted( 66749 ) )
      return false;
    player->updateQuestsCompleted( 66749 );
    if( !talk( 4665779, 131162, 131162, 0 ) )
      return false;
    for( auto layout : { 3642867, 1141249, 4082176, 5582997 } )
      if( !talk( layout, 720905, 720905, 3 ) )
        return false;
    player->setRewardFlag( static_cast< Common::UnlockEntry >( 3 ) );
    if( !talk( 3642867, 720905, 720905, 0 ) || !talk( 2539960, 393222, 393222, 2 ) ||
        !talk( 1140471, 393220, 393220, 2 ) || !talk( 2367401, 393221, 393221, 2 ) )
      return false;
    player->setRewardFlag( static_cast< Common::UnlockEntry >( 5 ) );
    return talk( 2539960, 393222, 393222, 4 ) && !player->isQuestCompleted( 66223 );
  }

  static bool testFantasticVoyage()
  {
    constexpr uint32_t id = 65925, giver = 2464941;
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    auto player = Entity::make_Player();
    player->setId( 0x1000000a );
    player->setClassJob( Common::ClassJob::Gladiator );
    player->setLevel( 10 );
    player->initInventory();
    player->setLookAt( Common::CharaLook::Race, 1 );
    player->setLookAt( Common::CharaLook::Tribe, 1 );
    player->setConfigFlags( Common::StoreNewItemsInArmouryChest );
    player->setConnected( true );
    auto zone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByTypeId( 141 );
    if( !zone )
      return false;
    player->setTerritoryTypeId( 141 );
    player->setTerritoryId( zone->getGuId() );
    auto& exd = Common::Service< Data::ExdData >::ref();
    auto pRace = exd.getRow< Excel::Race >( 1 );
    auto pJob = exd.getRow< Excel::ClassJob >( static_cast< uint8_t >( Common::ClassJob::Gladiator ) );
    if( !pRace || !pJob )
      return false;
    // Use the same race and class rows as character creation.
    const std::pair< Common::GearSetSlot, uint32_t > kit[] = {
      { Common::MainHand, pJob->data().InitWeapon[ 0 ] },
      { Common::Body, pRace->data().Body[ 0 ] }, { Common::Hands, pRace->data().Hand[ 0 ] },
      { Common::Legs, pRace->data().Leg[ 0 ] }, { Common::Feet, pRace->data().Foot[ 0 ] }
    };
    std::map< Common::GearSetSlot, ItemPtr > starter;
    for( const auto& [ slot, catalog ] : kit )
    {
      auto item = player->createItem( catalog );
      if( !item || !player->updateContainer( Common::GearSet0, slot, item ) )
        return false;
      starter.emplace( slot, item );
    }
    auto intact = [&]() {
      for( const auto& [ slot, item ] : starter )
        if( player->getItemAt( Common::GearSet0, slot ) != item )
          return false;
      return player->getFreeSlotsInBags() == 100 && !player->getItemAt( Common::ArmoryLegs, 0 );
    };
    player->getQuestByIndex( 0 ) = World::Quest( id - 65536, 255, 0 );
    const auto expectedXp = OfflineRules::scale( 455, OfflineRules::get().questExp );
    const auto expectedGil = OfflineRules::scale( 122, OfflineRules::get().questGil );
    auto prompt = [&]() {
      events.eventStart( *player, giver, id, Event::EventHandler::Talk, 0, 0 );
      if( !scripts.onTalk( *player, giver, id ) )
        return false;
      events.handleReturnEventScene( *player, id, 1, 0, 1, { 1 } );
      return player->getEvent( id ) && player->getEvent( id )->acceptsReturn( 2 );
    };
    if( !prompt() )
      return false;
    events.handleReturnEventScene( *player, id, 2, Common::EVENT_SCENE_ERROR_USER_CANCEL, 0, {} );
    if( !player->hasQuest( id ) || !intact() || !prompt() )
      return false;
    const auto xp = player->getCurrentExp();
    const auto gil = player->getCurrency( Common::CurrencyType::Gil );
    events.handleReturnEventScene( *player, id, 2, 0, 2, { 1, 0 } );
    const auto xpAfter = player->getCurrentExp();
    const auto gilAfter = player->getCurrency( Common::CurrencyType::Gil );
    const bool afterCompletion = intact();
    events.handleReturnEventScene( *player, id, 2, 0, 2, { 1, 0 } );
    const bool noReward = afterCompletion && intact();
    // Independently acquired equipment must still pass the normal equip checks.
    auto sword = player->addItem( 1602, 1 );
    auto legs = player->addItem( 3311, 1 );
    if( !sword || !legs )
      return false;
    player->swapItem( Common::ArmoryMain, 0, Common::GearSet0, Common::MainHand );
    player->swapItem( Common::ArmoryLegs, 0, Common::GearSet0, Common::Legs );
    const bool replaced = player->getEquippedWeapon() == sword &&
        player->getItemAt( Common::GearSet0, Common::Legs ) == legs &&
        player->getItemAt( Common::ArmoryMain, 0 ) == starter.at( Common::MainHand ) &&
        player->getItemAt( Common::ArmoryLegs, 0 ) == starter.at( Common::Legs ) &&
        player->getItemAt( Common::GearSet0, Common::Body ) == starter.at( Common::Body ) &&
        player->getItemAt( Common::GearSet0, Common::Hands ) == starter.at( Common::Hands ) &&
        player->getItemAt( Common::GearSet0, Common::Feet ) == starter.at( Common::Feet );
    const bool passed = noReward && replaced && player->isQuestCompleted( id ) && !player->hasQuest( id ) &&
        !player->getEventCount() && xpAfter == xp + expectedXp &&
        gilAfter == gil + expectedGil && player->getCurrentExp() == xpAfter &&
        player->getCurrency( Common::CurrencyType::Gil ) == gilAfter;
    // Keep the unassigned test inventory empty for subsequent shop fixtures.
    auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
    std::vector< ItemPtr > created{ sword, legs };
    for( const auto& [ slot, item ] : starter )
      created.push_back( item );
    bool stored = true;
    auto& items = Common::Service< Manager::ItemMgr >::ref();
    for( const auto& item : created )
    {
      if( !item )
        return false;
      auto saved = items.loadItem( item->getUId() );
      stored &= saved && saved->getId() == item->getId();
      db.execute( "DELETE FROM charaglobalitem WHERE CharacterId = 0 AND catalogId = " +
                  std::to_string( item->getId() ) + " AND itemId = " + std::to_string( item->getUId() ) );
    }
    return passed && stored;
  }

  static bool testBloodiedAndBowed()
  {
    constexpr uint32_t id = 65924, recipient = 2464316, itemId = 4552;
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    auto player = Entity::make_Player();
    player->setId( 0x1000000a );
    player->setClassJob( Common::ClassJob::Gladiator );
    player->setLevel( 10 );
    player->initInventory();
    player->setConnected( true );
    player->getQuestByIndex( 0 ) = World::Quest( id - 65536, 255, 0 );
    auto zone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByTypeId( 141 );
    if( !zone )
      return false;
    player->setTerritoryTypeId( 141 );
    player->setTerritoryId( zone->getGuId() );
    auto bagItem = player->addItem( itemId, 2 );
    Inventory::InventoryContainerPair location;
    if( !bagItem || bagItem->getStackSize() != 2 || !player->findFirstItemWithId( itemId, location ) )
      return false;
    const auto bagUid = bagItem->getUId();
    player->splitItem( location.first, location.second, Common::HandIn, 0, 1 );
    auto handItem = player->getItemAt( Common::HandIn, 0 );
    auto bagAfter = player->getItemAt( location.first, location.second );
    if( !handItem || handItem->getId() != itemId || handItem->getStackSize() != 1 ||
        !bagAfter || bagAfter->getId() != itemId || bagAfter->getStackSize() != 1 || handItem == bagAfter )
      return false;
    const auto handUid = handItem->getUId();
    auto bagStacks = [ & ]() {
      uint32_t stacks = 0;
      for( auto bag : { Common::Bag0, Common::Bag1, Common::Bag2, Common::Bag3 } )
        for( uint16_t slot = 0; slot < 25; ++slot )
          if( auto pItem = player->getItemAt( bag, slot ); pItem && pItem->getId() == itemId )
          {
            if( pItem->getStackSize() != 1 )
              return 0u;
            ++stacks;
          }
      return stacks;
    };
    if( bagStacks() != 1 )
      return false;
    auto open = [ & ]() {
      events.eventStart( *player, recipient, id, Event::EventHandler::Talk, 0, 0 );
      if( !scripts.onTalk( *player, recipient, id ) )
        return false;
      auto event = player->getEvent( id );
      return event && event->acceptsReturn( 2 );
    };
    if( !open() )
      return false;
    events.handleReturnEventScene( *player, id, 2, 0, 1, { 1 } );
    if( !player->getEvent( id ) || !player->getEvent( id )->acceptsReturn( 3 ) )
      return false;
    events.handleReturnEventScene( *player, id, 3, Common::EVENT_SCENE_ERROR_USER_CANCEL, 0, {} );
    handItem = player->getItemAt( Common::HandIn, 0 );
    if( !player->hasQuest( id ) || player->isQuestCompleted( id ) || !handItem ||
        handItem->getId() != itemId || handItem->getStackSize() != 1 || handItem->getUId() != handUid ||
        bagStacks() != 1 )
      return false;
    if( !open() )
      return false;
    events.handleReturnEventScene( *player, id, 2, 0, 1, { 1 } );
    if( !player->getEvent( id ) || !player->getEvent( id )->acceptsReturn( 3 ) )
      return false;
    const auto xp = player->getCurrentExp();
    const auto gil = player->getCurrency( Common::CurrencyType::Gil );
    events.handleReturnEventScene( *player, id, 3, 0, 2, { 1, 5824 } );
    const auto xpAfter = player->getCurrentExp();
    const auto shards = player->getItemAt( Common::Crystal, 0 );
    Inventory::InventoryContainerPair rewardSlot;
    auto reward = player->findFirstItemWithId( 5824, rewardSlot ) ?
                  player->getItemAt( rewardSlot.first, rewardSlot.second ) : nullptr;
    const bool consumed = !player->getItemAt( Common::HandIn, 0 ) && bagStacks() == 1 &&
        bagAfter->getUId() == bagUid && bagAfter->getStackSize() == 1;
    events.handleReturnEventScene( *player, id, 3, 0, 2, { 1, 5824 } );
    auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
    // Sapphire retires consumed items with a soft delete.
    auto traded = db.queryOne( "SELECT deleted FROM charaglobalitem WHERE CharacterId = 0 AND catalogId = 4552 AND itemId = " +
                                std::to_string( handUid ) );
    const bool passed = consumed && player->isQuestCompleted( id ) && !player->hasQuest( id ) &&
        !player->getEventCount() && !player->getItemAt( Common::HandIn, 0 ) && bagStacks() == 1 &&
        bagAfter->getUId() == bagUid && bagAfter->getStackSize() == 1 &&
        player->getCurrentExp() == xpAfter && xpAfter == xp + OfflineRules::scale( 892, OfflineRules::get().questExp ) &&
        player->getCurrency( Common::CurrencyType::Gil ) == gil && reward &&
        shards && shards->getId() == 2 && shards->getStackSize() == 19 &&
        traded && traded->get< uint32_t >( 1 ) == 1;
    for( auto item : { bagAfter, handItem, shards, reward } )
      if( item )
        db.execute( "DELETE FROM charaglobalitem WHERE CharacterId = 0 AND catalogId = " +
                    std::to_string( item->getId() ) + " AND itemId = " + std::to_string( item->getUId() ) );
    return passed;
  }

  static bool testPugilistHuntDialogue()
  {
    constexpr uint32_t id = 66069, hamon = 3947222;
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    auto player = Entity::make_Player();
    player->setId( 0x1000000a );
    player->setClassJob( Common::ClassJob::Pugilist );
    player->setLevel( 1 );
    auto zone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByTypeId( 130 );
    if( !zone )
      return false;
    player->setTerritoryTypeId( 130 );
    player->setTerritoryId( zone->getGuId() );
    auto& quest = player->getQuestByIndex( 0 );
    quest = World::Quest( id - 65536, 1, 0 );
    auto talk = [&]( uint16_t scene ) {
      events.eventStart( *player, hamon, id, Event::EventHandler::Talk, 0, 0 );
      return scripts.onTalk( *player, hamon, id ) && player->getEvent( id ) && player->getEvent( id )->acceptsReturn( scene );
    };
    if( !talk( 2 ) )
      return false;
    events.handleReturnEventScene( *player, id, 2, 0, 1, { 1 } );
    if( player->getEventCount() || quest.getSeq() != 2 )
      return false;
    // On return from the hunt, Hamon explains the Hunting Log before the reward window.
    quest.setSeq( 255 );
    if( !talk( 3 ) )
      return false;
    events.handleReturnEventScene( *player, id, 3, 0, 0, {} );
    if( !player->getEvent( id ) || !player->getEvent( id )->acceptsReturn( 4 ) )
      return false;
    events.handleReturnEventScene( *player, id, 4, Common::EVENT_SCENE_ERROR_USER_CANCEL, 0, {} );
    return !player->getEventCount() && quest.getSeq() == 255 && !player->isQuestCompleted( id );
  }

  static bool testLavenderBedsFerries()
  {
    constexpr uint32_t quest = 66748, cityFerry = 131158, shroudFerry = 131150, picker = 0x140001;
    constexpr uint32_t romarique = 2230023, skipper = 4506682;
    auto& mgr = Common::Service< Manager::TerritoryMgr >::ref();
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    auto& tasks = Common::Service< Manager::TaskMgr >::ref();
    auto pPlayer = Entity::make_Player();
    pPlayer->setId( 0x1000000A );
    pPlayer->setClassJob( Common::ClassJob::Lancer );
    pPlayer->setLevel( 20 );
    pPlayer->setLookAt( Common::CharaLook::Tribe, 1 );
    pPlayer->initInventory();
    pPlayer->setConnected( true );
    auto place = [ & ]( uint16_t type ) {
      auto zone = mgr.getTerritoryByTypeId( type );
      if( !zone )
        return false;
      pPlayer->setTerritoryTypeId( type );
      pPlayer->setTerritoryId( zone->getGuId() );
      return true;
    };
    auto talk = [ & ]( uint32_t actor, uint32_t id ) {
      events.eventStart( *pPlayer, actor, id, Event::EventHandler::Talk, 0, 0 );
      if( !scripts.onTalk( *pPlayer, actor, id ) )
        return false;
      events.checkEvent( *pPlayer, id );
      return true;
    };
    auto openPicker = [ & ]( uint32_t actor, uint32_t ferry ) {
      if( !talk( actor, ferry ) )
        return false;
      events.handleReturnEventScene( *pPlayer, ferry, 0, 0, 1, { 1 } );
      auto event = pPlayer->getEvent( picker );
      return event && event->getEventType() == Event::EventHandler::Nest && event->acceptsReturn( 0 );
    };
    auto arrive = [ & ]( uint32_t ward ) {
      events.handleReturnEventScene( *pPlayer, picker, 0, 0, 2, { 1, ward } );
      tasks.update( Common::Util::getTimeMs() );
      tasks.update( Common::Util::getTimeMs() + 1100 );
      auto zone = mgr.getTerritoryByGuId( ( 340u << 16 ) | ward );
      if( !zone || pPlayer->getTerritoryId() != zone->getGuId() || pPlayer->getEventCount() ||
          Common::Util::distance( pPlayer->getPos(), { 10.3954f, 2.6109f, 204.643f } ) > 0.1f )
        return false;
      Common::Service< Manager::WarpMgr >::ref().finishWarp( *pPlayer );
      zone->removeActor( pPlayer );
      return true;
    };

    // Keep this fixture in memory. Awarding the quest's gil would populate
    // the unassigned character's inventory before the shop tests.
    auto& progress = pPlayer->getQuestByIndex( 0 );
    progress = World::Quest( quest - 0x10000, 1, 0 );
    if( !place( 133 ) || !talk( romarique, cityFerry ) || pPlayer->getEventCount() ||
        !place( 148 ) || !talk( 4505910, quest ) )
      return false;
    events.handleReturnEventScene( *pPlayer, quest, 2, 0, 0, {} );
    if( progress.getSeq() != 2 || !openPicker( skipper, shroudFerry ) )
      return false;
    events.handleReturnEventScene( *pPlayer, picker, 0, 0, 1, { 0 } );
    tasks.update( Common::Util::getTimeMs() );
    tasks.update( Common::Util::getTimeMs() + 1100 );
    if( pPlayer->getEventCount() || pPlayer->getTerritoryTypeId() != 148 ||
        !openPicker( skipper, shroudFerry ) || !arrive( 0 ) )
      return false;

    events.eventStart( *pPlayer, pPlayer->getId(), quest, Event::EventHandler::EnterTerritory, 0, 340 );
    scripts.onEnterTerritory( *pPlayer, quest, 340, 0 );
    events.handleReturnEventScene( *pPlayer, quest, 3, 0, 0, {} );
    if( !talk( 4573403, quest ) )
      return false;
    events.handleReturnEventScene( *pPlayer, quest, 5, 0, 0, {} );
    if( progress.getSeq() != 255 )
      return false;
    progress = World::Quest();
    pPlayer->updateQuestsCompleted( quest );
    return place( 133 ) && openPicker( romarique, cityFerry ) && arrive( 3 );
  }

  static bool testCompanyOaths()
  {
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    struct Oath
    {
      uint32_t eventId, officer;
      uint16_t territory;
      uint8_t company;
    };
    const Oath oaths[] = { { 66219, 3975025, 132, 2 }, { 66220, 4058244, 128, 1 }, { 66221, 3643460, 130, 3 } };
    for( const auto& [ id, officer, territory, company ] : oaths )
    {
      auto player = Entity::make_Player();
      player->setId( 0x1000000a );
      player->setTerritoryTypeId( territory );
      // Seed an in-memory offer so this replay never inserts a saved quest.
      auto& quest = player->getQuestByIndex( 0 );
      quest = Quest( static_cast< uint16_t >( id ), 0, 0 );
      const auto talk = [ & ]( uint32_t actor, uint16_t scene ) {
        events.eventStart( *player, actor, id, Event::EventHandler::Talk, 0, 0 );
        return scripts.onTalk( *player, actor, id ) && player->getEvent( id ) &&
               player->getEvent( id )->acceptsReturn( scene );
      };
      if( !talk( officer, 0 ) )
        return false;
      events.handleReturnEventScene( *player, id, 0, 0, 1, { 1 } );
      events.handleReturnEventScene( *player, id, 1, 0, 0, {} );
      auto event = player->getEvent( id );
      if( !event || !event->acceptsReturn( 2 ) || !event->getSceneYieldCallback() )
        return false;
      events.handleYieldEventScene( *player, id, 1, 230, 1, { company } );
      events.handleYieldEventScene( *player, id, 2, 230, 1, { company % 3u + 1 } );
      events.handleYieldEventScene( *player, id, 2, 230, 0, { company } );
      if( player->getGc() || quest.getSeq() )
        return false;

      // The client sends one argument in a two-word packet and needs the
      // company and rank before it can return from scene 2.
      events.handleYieldEventScene( *player, id, 2, 230, 1, { company, 0 } );
      if( player->getGc() != company || player->getGcRankArray()[ company - 1 ] != 1 ||
          quest.getSeq() != 255 || !event->acceptsReturn( 2 ) )
        return false;
      events.handleReturnEventScene( *player, id, 2, 0, 0, {} );
      if( player->getEventCount() || player->isOccupiedByEvent() )
        return false;
      player->setTerritoryTypeId( 212 );
      if( !talk( 4147225, 3 ) )
        return false;
      events.handleReturnEventScene( *player, id, 3, Common::EVENT_SCENE_ERROR_USER_CANCEL, 0, {} );
      if( player->getEventCount() || quest.getSeq() != 255 )
        return false;
    }
    return true;
  }

  static bool testQuestNotices()
  {
    using namespace Network::Packets;
    using namespace Network::Packets::WorldPackets::Server;
    using Kind = Notifications::ActiveQuestChanged::Kind;
    static_assert( sizeof( FFXIVIpcNotice2 ) == 16 && offsetof( FFXIVIpcNotice2, args ) == 8 );
    auto player = Entity::make_Player();
    auto& events = Common::Service< Manager::EventMgr >::ref();
    constexpr uint8_t slot = 10;
    auto& quest = player->getQuestByIndex( slot );
    auto publish = [ & ]( Kind kind ) {
      return makeQuestUpdatePackets( { *player, quest.getId(), slot, kind } );
    };
    auto journalOnly = [ & ]( Kind kind ) {
      auto packets = publish( kind );
      return packets.size() == 1 && std::dynamic_pointer_cast< ZoneChannelPacket< FFXIVIpcQuest > >( packets.front() );
    };
    auto expect = [ & ]( uint8_t next, uint8_t todo, uint32_t total = 0 ) {
      quest.setSeq( next );
      auto packets = publish( Kind::Updated );
      if( packets.size() != 2 )
        return false;
      auto notice = std::dynamic_pointer_cast< EventNotice2Packet >( packets.front() );
      auto journal = std::dynamic_pointer_cast< ZoneChannelPacket< FFXIVIpcQuest > >( packets.back() );
      if( !notice || !journal || notice->ipcType() != 0x1E9 || journal->ipcType() != 0x1E1 ||
          journal->data().index != slot || journal->data().questInfo.c.sequence != next )
        return false;
      const auto& data = notice->data();
      return data.handlerId == ( 0x10000u | quest.getId() ) && data.noticeId == todo &&
             data.numOfArgs == ( total ? 2 : 0 ) && data.args[ 0 ] == total && data.args[ 1 ] == total;
    };

    // emote_quest has five consecutive, zero-argument notices in slot 10.
    quest = World::Quest( 40, 1, 0 );
    if( !journalOnly( Kind::Added ) )
      return false;
    for( uint8_t i = 0; i < 5; ++i )
      if( !expect( i == 4 ? 255 : i + 2, i ) || !journalOnly( Kind::Updated ) )
        return false;
    if( !journalOnly( Kind::Completed ) )
      return false;

    // quest_cure starts mid-quest. A login snapshot must not replay old steps.
    quest = World::Quest( 92, 4, 0 );
    player->getQuestNotices( slot ).reset( quest.getId(), quest.getSeq() );
    if( !expect( 5, 3 ) || !expect( 6, 4 ) )
      return false;
    quest.setSeq( 4 );
    if( !journalOnly( Kind::Updated ) || !expect( 255, 3 ) || !journalOnly( Kind::Removed ) )
      return false;

    // quest_say_progression_noughts_and_crosses ends with objective 1 at 2/2.
    quest = World::Quest( 67192 - 65536, 2, 0 );
    if( !journalOnly( Kind::Added ) )
      return false;
    events.sendEventNotice( *player, 67192, 1, 2, 1, 2 );
    quest.setUI8AL( 1 );
    if( !journalOnly( Kind::Updated ) || !expect( 255, 1, 2 ) )
      return false;

    // quest_battle3 and quest_battle4 show two objectives in sequence 2.
    // The script already sent row 2. Only row 1 is due at the transition.
    quest = World::Quest( 67162 - 65536, 2, 0 );
    if( !journalOnly( Kind::Added ) )
      return false;
    events.sendEventNotice( *player, 67162, 2 );
    quest.setBitFlag8( 2, true );
    if( !journalOnly( Kind::Updated ) || !expect( 255, 1 ) )
      return false;

    // Preserve a script's count and icon and avoid a second check-off.
    quest = World::Quest( 67156 - 65536, 1, 0 );
    if( !journalOnly( Kind::Added ) )
      return false;
    events.sendNotice( *player, 67156, 0, { 3, 3, 22627 } );
    quest.setSeq( 255 );
    if( !journalOnly( Kind::Updated ) || !journalOnly( Kind::Removed ) )
      return false;
    quest = World::Quest( 65974 - 65536, 2, 0 );
    if( !journalOnly( Kind::Added ) )
      return false;
    quest.setUI8AL( 3 );
    if( !journalOnly( Kind::Updated ) || !expect( 3, 1 ) )
      return false;

    // A kill can update the journal without changing sequence. Resume a hunt
    // in progress, then complete it with the script's counter already reset.
    auto& notices = player->getQuestNotices( slot );
    quest = World::Quest( 65912 - 65536, 2, 0 );
    quest.setUI8AL( 2 );
    notices.reset( quest.getId(), quest.getSeq() );
    auto before = quest;
    quest.setUI8AL( 3 );
    auto hunt = notices.killProgress( before, quest, 771, 218, 0 );
    if( hunt.todo != 1 || hunt.count != 3 || hunt.total != 4 ||
        notices.killProgress( before, quest, 770, 218, 0 ).count ||
        notices.killProgress( quest, quest, 771, 218, 0 ).count )
      return false;
    auto plain = std::dynamic_pointer_cast< EventNotice2Packet >(
      makeQuestCountPacket( *player, 65912, hunt.todo, hunt.count, hunt.total ) );
    if( !plain || plain->data().numOfArgs != 2 || plain->data().args[ 0 ] != 3 || plain->data().args[ 1 ] != 4 )
      return false;
    events.sendEventNotice( *player, 65912, 1, 2, 3, 4 );
    if( notices.killProgress( before, quest, 771, 218, 0 ).count || !journalOnly( Kind::Updated ) )
      return false;
    before = quest;
    quest.setUI8AL( 0 );
    quest.setSeq( 255 );
    if( notices.killProgress( before, quest, 771, 218, 0 ).count || !expect( 255, 1, 4 ) )
      return false;

    // Two layouts of the same creature. Only a matching layout is credited.
    quest = World::Quest( 65917 - 65536, 1, 0 );
    if( !journalOnly( Kind::Added ) )
      return false;
    before = quest;
    quest.setUI8F( 1 );
    if( notices.killProgress( before, quest, 12, 0, 3838969 ).count )
      return false;
    quest.setUI8AL( 1 );
    if( notices.killProgress( before, quest, 12, 0, 3838969 ).count != 1 ||
        notices.killProgress( before, quest, 12, 0, 3838968 ).count )
      return false;

    // Completing a parallel hunt already counted as 3/3 should leave only
    // the other two targets to check off on the sequence transition.
    quest = World::Quest( 65559 - 65536, 2, 0 );
    quest.setUI8BL( 2 );
    if( !journalOnly( Kind::Added ) )
      return false;
    before = quest;
    quest.setUI8BL( 3 );
    auto parallel = notices.killProgress( before, quest, 47, 47, 0 );
    if( parallel.todo != 3 || parallel.count != 3 || parallel.total != 3 ||
        notices.killProgress( before, quest, 47, 48, 0 ).count )
      return false;
    events.sendEventNotice( *player, 65559, 3, 2, 3, 3 );
    if( !journalOnly( Kind::Updated ) )
      return false;
    quest.setSeq( 255 );
    const auto remaining = publish( Kind::Updated );
    if( remaining.size() != 3 )
      return false;
    for( size_t i = 0; i < 2; ++i )
    {
      auto check = std::dynamic_pointer_cast< EventNotice2Packet >( remaining[ i ] );
      if( !check || check->data().noticeId != i + 1 )
        return false;
    }

    // Wild boar tusks have one item definition. Balloon fingers share
    // their quest with two bottles, so the script supplies the icon.
    auto drop = std::dynamic_pointer_cast< EventNotice4Packet >( makeQuestCountPacket( *player, 65592, 2, 4, 10 ) );
    if( !drop || drop->ipcType() != 0x1EA || drop->data().handlerId != 65592 || drop->data().noticeId != 2 ||
        drop->data().numOfArgs != 3 || drop->data().args[ 0 ] != 4 || drop->data().args[ 1 ] != 10 ||
        drop->data().args[ 2 ] != player->getQuestItemIcon( 2000236 ) || questDropIcon( *player, 65974, 7 ) ||
        player->getQuestItemIcon( 2000233 ) != 25911 )
      return false;
    quest = World::Quest( 65974 - 65536, 8, 0 );
    if( !journalOnly( Kind::Added ) )
      return false;
    for( uint8_t i = 1; i <= 6; ++i )
    {
      before = quest;
      quest.setUI8AL( i );
      quest.setUI8BL( i );
      const auto progress = notices.killProgress( before, quest, 17, 17, 0 );
      if( progress.todo != 7 || progress.count != i || progress.total != 6 )
        return false;
      events.sendNotice( *player, 65974, 7, { i, 6, 25911 } );
      if( notices.killProgress( before, quest, 17, 17, 0 ).count )
        return false;
      if( i == 6 )
      {
        quest.setUI8AL( 0 );
        quest.setSeq( 9 );
      }
      if( !journalOnly( Kind::Updated ) )
        return false;
    }
    Logger::info( "Quest kill notices passed hunt counts, enemy filters, drop icons and final kill deduplication" );
    Logger::info( "Quest notices passed captured order, counts, parallel objectives, retries and script deduplication" );
    return true;
  }

  static bool testQuestRewardLevels()
  {
    auto player = Entity::make_Player();
    player->setId( 0x1000000e );
    player->setClassJob( Common::ClassJob::Marauder );
    player->setLevel( 20 );
    player->initInventory();
    auto& quests = Common::Service< Manager::QuestMgr >::ref();
    const auto rate = OfflineRules::get().questExp;
    // The 3.3 For Friendship turn-in awards 110 EXP at class level 1 + offset 1.
    // Check actual credit, including the configured multiplier, on a higher-level job.
    constexpr struct { uint32_t id, baseExp; } rewards[] = {
      { 65576, 110 },  // For Friendship
      { 65643, 50 },   // Coming to Limsa Lominsa, no offset
      { 65653, 110 },  // A Thousand Words, 1 + 1
      { 66000, 1950 }, // Further Afield, 5 + 1
      { 66001, 2240 }, // Washed Up, 5 + 2
      { 66022, 637 },  // Kobolds Ahoy, 4 + 4, truncate before scaling
    };
    bool passed = true;
    for( const auto& reward : rewards )
    {
      player->setCurrentExp( 0 );
      const auto expected = OfflineRules::scale( reward.baseExp, rate );
      if( !quests.giveQuestRewards( *player, static_cast< uint16_t >( reward.id ), 0 ) ||
          player->getCurrentExp() != expected )
      {
        Logger::error( "Quest {} expected {} EXP, received {}", reward.id, expected, player->getCurrentExp() );
        passed = false;
        break;
      }
    }
    if( !passed )
      return false;
    Logger::info( "Gridania and Limsa quest EXP matched adjusted reward levels at {}%", rate );
    return true;
  }

  static bool testGridaniaScenes( Sapphire::Territory& zone )
  {
    using Flag = Common::PlayerCondition;
    using Handler = Event::EventHandler;
    constexpr uint32_t opening = 0x130002, quest = 65575;
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    auto script = scripts.getNativeScriptHandler().getScript< ScriptAPI::QuestScript >( quest );
    if( !script )
      return false;
    auto actor = Entity::make_Player();
    actor->setId( 0x1000000a );
    actor->setClassJob( Common::ClassJob::Lancer );
    actor->setLevel( 1 );
    actor->setLookAt( Common::CharaLook::Tribe, 1 );
    actor->initInventory();
    actor->setTerritoryTypeId( zone.getTerritoryTypeId() );
    actor->setTerritoryId( zone.getGuId() );
    actor->setOpeningSequence( 0 );
    const auto answer = [ & ]( uint32_t id, uint16_t scene, bool movie, uint32_t choice = 0 ) {
      auto event = actor->getEvent( id );
      if( !event || !event->acceptsReturn( scene ) || actor->isInCutscene() != movie ||
          !actor->hasCondition( Flag::InQuestEvent ) || actor->hasCondition( Flag::InNpcEvent ) )
      {
        Logger::error( "Gridania handler {} scene {} returned with unexpected occupation", id, scene );
        return false;
      }
      events.handleReturnEventScene( *actor, id, scene, Common::EVENT_SCENE_SUCCESS, 1, { choice } );
      return true;
    };
    const auto enter = [ & ]() {
      events.eventStart( *actor, actor->getId(), opening, Handler::EnterTerritory, 0, 183 );
      return scripts.onEnterTerritory( *actor, opening, 0, 0 );
    };
    if( !enter() || !answer( opening, 0, true, 1 ) )
      return false;
    // The opening creates an actual ring. Keep the unassigned inventory
    // empty for subsequent fixtures, as in testQuestRewardLevels.
    auto ring = actor->getItemAt( Common::Bag0, 0 );
    if( !ring )
      ring = actor->getItemAt( Common::ArmoryRing, 0 );
    if( !ring || ring->getId() != 4423 )
      return false;
    auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
    db.execute( "DELETE FROM charaglobalitem WHERE CharacterId = 0 AND catalogId = 4423 AND itemId = " +
                std::to_string( ring->getUId() ) );
    if( !answer( opening, 1, false ) ||
        actor->isOccupiedByEvent() || actor->getOpeningSequence() != 1 ||
        !enter() || !answer( opening, 40, false ) || actor->getEventCount() )
      return false;

    World::Quest offer( static_cast< uint16_t >( quest ), 0, 0 );
    events.eventStart( *actor, 1001148, quest, Handler::Talk, 0, 0 );
    script->onTalk( offer, *actor, 1001148 );
    if( !answer( quest, 0, false, 1 ) || !answer( quest, 1, true ) || !answer( quest, 2, false ) ||
        actor->getEventCount() != 2 || !answer( opening, 30, false ) ||
        actor->isOccupiedByEvent() || actor->getEventCount() || !actor->hasQuest( quest ) )
      return false;

    events.eventStart( *actor, 1001140, quest, Handler::Talk, 0, 0 );
    script->onTalk( actor->getQuestByIndex( actor->getQuestIndex( static_cast< uint16_t >( quest ) ) ), *actor, 1001140 );
    // Cancel at the reward prompt. The quest stays active but the lock must end.
    if( !answer( quest, 4, true ) || !answer( quest, 5, false ) || !actor->hasQuest( quest ) ||
        actor->getEventCount() || actor->isOccupiedByEvent() )
      return false;
    actor->removeQuest( static_cast< uint16_t >( quest ) );
    Logger::info( "Gridania opening, quest acceptance, nested tutorial and reward cancellation passed" );
    return true;
  }

  static bool testQuestObjectCasts( Sapphire::Territory& zone )
  {
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    struct Cast
    {
      uint32_t quest;
      uint8_t sequence;
      uint32_t object;
      uint16_t action, milliseconds;
    };
    // These are object base IDs. The Bard and Dragoon replays also check layout dispatch.
    const Cast casts[] = {
      { 65901, 1, 2005113, 2, 2000 },
      { 66390, 2, 2002676, 1, 2000 }, { 66390, 3, 2002675, 1, 2000 },
      { 66425, 1, 2002261, 1, 2000 }, { 66425, 1, 2002111, 1, 2000 }, { 66425, 1, 2002110, 1, 2000 },
      { 66453, 2, 2002320, 32, 5000 },
      { 66462, 1, 2002157, 1, 2000 }, { 66463, 1, 2002158, 1, 2000 },
      { 66475, 1, 2002170, 1, 2000 }, { 66475, 2, 2002590, 1, 2000 },
      { 66476, 4, 2002174, 1, 2000 }, { 66476, 5, 2002175, 1, 2000 },
      { 66510, 1, 2002193, 11, 2000 },
      { 66562, 4, 2002453, 1, 2000 }, { 66562, 6, 2002672, 1, 2000 }, { 66562, 8, 2002673, 1, 2000 },
      { 66588, 1, 2002308, 3, 5000 }, { 66588, 1, 2002309, 3, 5000 }, { 66588, 1, 2002310, 3, 5000 },
      { 66588, 4, 2002311, 3, 5000 }, { 66589, 1, 2002312, 3, 5000 },
      { 66594, 1, 2002348, 1, 2000 }, { 66594, 1, 2002349, 1, 2000 },
      { 66594, 1, 2002350, 1, 2000 }, { 66594, 1, 2002351, 1, 2000 },
      { 66756, 7, 2002968, 50, 5000 }, { 66756, 7, 2002969, 50, 5000 },
      { 66756, 7, 2002970, 50, 5000 }, { 66756, 7, 2002971, 50, 5000 },
      { 67068, 8, 2004284, 10, 2000 },
    };
    for( const auto& row : casts )
    {
      auto player = Entity::make_Player();
      player->setId( 0x10000001 );
      player->setTerritoryId( zone.getGuId() );
      player->setTerritoryTypeId( zone.getTerritoryTypeId() );
      player->setHp( 100 );
      player->setClassJob( row.quest == 66594 ? Common::ClassJob::Paladin : Common::ClassJob::Warrior );
      player->setLevel( 50 );
      auto& quest = player->getQuestByIndex( 0 );
      quest = World::Quest( static_cast< uint16_t >( row.quest ), row.sequence, 0 );
      // Start after the guards have been defeated, before the object is collected.
      for( uint8_t bit = 1; bit <= 8; ++bit )
        quest.setBitFlag16( bit, true );
      const auto before = quest;
      auto script = scripts.getNativeScriptHandler().getScript< ScriptAPI::QuestScript >( row.quest );
      if( !script )
        return false;
      events.eventStart( *player, row.object, row.quest, Event::EventHandler::Talk, 0, 0 );
      script->onTalk( quest, *player, row.object );
      events.checkEvent( *player, row.quest );
      auto action = player->getCurrentAction();
      if( !action || action->getId() != row.action || action->getCastTime() != row.milliseconds )
      {
        Logger::error( "Wrong cast for quest {} object {}", row.quest, row.object );
        return false;
      }
      action->interrupt();
      player->setCurrentAction( nullptr );
      if( player->getEventCount() || quest != before )
        return false;
    }
    Logger::info( "Quest object cast IDs, durations and interruption passed for {} steps", std::size( casts ) );
    return true;
  }

  bool testGridaniaQuests( Sapphire::Territory& zone )
  {
    if( !testQuestObjectCasts( zone ) )
      return false;
    if( !testGridaniaScenes( zone ) )
    {
      Logger::error( "Gridania scripted scene sequence failed" );
      return false;
    }
    if( !testQuestRewardLevels() )
      return false;
    if( !testQuestNotices() )
    {
      Logger::error( "Quest objective notices did not match the 3.3 packet captures" );
      return false;
    }
    if( !testCompanyOaths() )
    {
      Logger::error( "Grand Company assignment or return to Minfilia failed" );
      return false;
    }
    Logger::info( "All three Grand Company assignment yields and officer event releases passed" );

    if( !testEarlyCityTalk() )
    {
      Logger::error( "Early city NPC dialogue or unlock transition failed" );
      return false;
    }
    Logger::info( "Ivory Sparrow, retainer vocate and levemete dialogue and unlock transitions passed" );
    if( !testFantasticVoyage() )
    {
      Logger::error( "Fantastic Voyage turn-in failed" );
      return false;
    }
    Logger::info( "Fantastic Voyage cancellation, no items, EXP, gil, duplicate reply, starter gear and equipment swaps passed" );
    if( !testBloodiedAndBowed() )
    {
      Logger::error( "Bloodied and Bowed hand-in failed" );
      return false;
    }
    Logger::info( "Bloodied and Bowed hand-in split, cancellation, consumption and duplicate reply passed" );
    if( !testPugilistHuntDialogue() )
    {
      Logger::error( "Way of the Pugilist hunt dialogue failed" );
      return false;
    }
    Logger::info( "Way of the Pugilist assignment, post-hunt dialogue and reward cancellation passed" );
    if( !testLavenderBedsFerries() )
    {
      Logger::error( "Lavender Beds ferry unlock or ward transfer failed" );
      return false;
    }
    Logger::info( "Lavender Beds first visit, quest unlock and Romarique ward transfer passed" );

    if( !testPrivateTerritoryLogin() )
    {
      Logger::error( "Private territory login failed" );
      return false;
    }
    Logger::info( "Private territory login and saved position passed" );

    auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
    auto& events = Common::Service< Manager::EventMgr >::ref();
    auto& exd = Common::Service< Data::ExdData >::ref();

    auto pCandidate = Entity::make_Player();
    auto pDragon = exd.getRow< Excel::Quest >( 66603 );
    if( !pDragon )
      return false;
    for( uint8_t level : { 14, 15 } )
    {
      pCandidate->setClassJob( Common::ClassJob::Marauder );
      pCandidate->setLevel( level );
      if( World::QuestRequirements::meetsClassLevel( pDragon->data(), *pCandidate ) )
        return false;

      pCandidate->setClassJob( Common::ClassJob::Lancer );
      pCandidate->setLevel( 30 );
      if( World::QuestRequirements::meetsClassLevel( pDragon->data(), *pCandidate ) != ( level == 15 ) )
        return false;
    }
    Logger::info( "Eye of the Dragon requires active Lancer 30 and learned Marauder 15" );

    if( !testRegionalQuests() )
      return false;

    for( auto id : { 65781u, 66211u } )
    {
      if( !testSastashaQuest( id ) )
        return false;
    }
    Logger::info( "Both Sastasha quest routes, unlock timing and Call of the Forest offer passed" );

    // Include all three starting classes and both branches required for Leia's Legacy.
    const uint32_t route[] = { 65575, 65621, 65659, 65660, 65564, 65737, 65981, 65732, 65664, 65711, 65734, 65661,
                               65665, 65712, 65910, 65912, 65913, 65915, 65916, 65692, 65917, 65918, 65920, 65695,
                               65923, 65697, 65982, 65983, 65984, 65985, 66043, 66210, 65781, 66212, 66213, 66214,
                               66196, 66045, 66046, 66154, 66155, 66156, 66157, 66158, 66110, 65808, 65879 };
    std::set< uint32_t > reachable;
    for( auto id : route )
    {
      auto pQuest = exd.getRow< Excel::Quest >( id );
      if( !pQuest || !scripts.getNativeScriptHandler().getScript< ScriptAPI::QuestScript >( id ) )
      {
        Logger::error( "Missing Gridania route quest {}", id );
        return false;
      }
      const auto& quest = pQuest->data();
      if( id != route[ 0 ] && !World::QuestRequirements::matches( quest.PrevQuest, quest.PrevQuestOperator,
          [ & ]( uint32_t required ) { return reachable.count( required ) != 0; }, false ) )
      {
        Logger::error( "Unreachable Gridania route quest {}, prerequisite operation {}", id, quest.PrevQuestOperator );
        return false;
      }
      reachable.insert( id );
    }

    // Keep each starting class, Sastasha route and Grand Company independent. Otherwise
    // an alternate prerequisite can mask a missing script in a different branch.
    const std::set< uint32_t > introductions{ 65621, 65659, 65660, 65644, 65645, 66104, 66105, 66106 };
    for( const auto introduction : introductions )
    {
      auto pIntro = exd.getRow< Excel::Quest >( introduction );
      if( !pIntro )
        return false;
      const auto& previous = pIntro->data().PrevQuest;
      const auto first = std::find_if( std::begin( previous ), std::end( previous ), []( auto id ) { return id != 0; } );
      if( first == std::end( previous ) )
        return false;
      const auto opening = *first;
      for( auto pirates : { 65781u, 66211u } )
      {
        for( auto company : { 66219u, 66220u, 66221u } )
        {
          std::set< uint32_t > complete;
          std::set< uint32_t > visiting;
          const auto visit = [ & ]( const auto& self, uint32_t id ) -> bool {
            if( complete.count( id ) )
              return true;
            if( ( introductions.count( id ) && id != introduction ) ||
                ( ( id == 65781 || id == 66211 ) && id != pirates ) ||
                ( id >= 66219 && id <= 66221 && id != company ) || !visiting.insert( id ).second )
              return false;

            auto pRow = exd.getRow< Excel::Quest >( id );
            if( !pRow || !scripts.getNativeScriptHandler().getScript< ScriptAPI::QuestScript >( id ) )
            {
              Logger::error( "Missing quest {} on the route to Titan via {}", id, company );
              return false;
            }
            const auto& data = pRow->data();
            const bool available = World::QuestRequirements::matches( data.PrevQuest, data.PrevQuestOperator,
              [ & ]( uint32_t required ) { return self( self, required ); }, id == opening );
            visiting.erase( id );
            if( available )
              complete.insert( id );
            return available;
          };
          if( !visit( visit, 66393 ) || !complete.count( opening ) || !complete.count( introduction ) ||
              !complete.count( pirates ) || !complete.count( company ) || !complete.count( 66322 ) || !complete.count( 66323 ) )
          {
            Logger::error( "Incomplete Titan route via {}, {} and {}", introduction, pirates, company );
            return false;
          }
        }
      }
    }
    Logger::info( "All eight starting class branches, both Sastasha scripts and three company paths to Titan passed" );
    // Include every alternative predecessor and the hard-primal unlocks required by Good Intentions.
    std::set< uint32_t > prerequisites;
    std::set< uint32_t > active;
    const auto checkRoute = [ & ]( const auto& self, uint32_t id ) -> bool {
      if( prerequisites.count( id ) )
        return true;
      auto row = exd.getRow< Excel::Quest >( id );
      if( !active.insert( id ).second || !row ||
          !scripts.getNativeScriptHandler().getScript< ScriptAPI::QuestScript >( id ) )
      {
        Logger::error( "Missing or circular quest battle prerequisite {}", id );
        return false;
      }
      for( auto previous : row->data().PrevQuest )
        if( previous && !self( self, previous ) )
          return false;
      active.erase( id );
      prerequisites.insert( id );
      return true;
    };
    for( auto id : { 65748, 65749, 66585, 66591, 66597, 66603, 66609, 66615, 66621, 66627, 66633 } )
      if( !checkRoute( checkRoute, id ) )
        return false;
    Logger::info( "Verified {} quests across the ARR job routes including alternative prerequisites", prerequisites.size() );
    for( auto id : { 65628, 65976, 65977, 66615, 66620, 67256, 67261, 67218, 67175, 67180, 67193, 66694 } )
      if( !checkRoute( checkRoute, id ) )
        return false;
    Logger::info( "Verified scripts for {} quests on the solo battle routes", prerequisites.size() );
    // A hard primal attunement restores access only. Good Intentions requires the actual clears.
    auto pStory = Entity::make_Player();
    pStory->setId( 0x1000000b );
    auto& duties = pStory->getDutyProgress();
    for( auto id : { 66584, 66693, 66694 } )
      pStory->updateQuestsCompleted( id );
    duties.restore( *pStory );
    const auto goodIntentions = exd.getRow< Excel::Quest >( 65899 );
    if( !goodIntentions )
      return false;
    const auto ready = [ & ] {
      const auto& row = goodIntentions->data();
      return World::QuestRequirements::matches( row.InstanceContent, row.InstanceContentOperator,
        [ & ]( uint32_t content ) { return duties.isCleared( content ); } );
    };
    for( auto content : { 20004, 20006, 20005 } )
      if( ready() || !duties.isUnlocked( content ) || !duties.complete( *pStory, content ) )
        return false;
    if( !ready() )
      return false;
    struct Finale { uint32_t quest, content; uint8_t unlock, clear; uint16_t territory; };
    for( const auto& gate : { Finale{ 66572, 20007, 4, 5, 140 }, Finale{ 66672, 15, 1, 255, 147 },
                              Finale{ 66060, 16, 2, 3, 212 } } )
    {
      auto& story = pStory->getQuestByIndex( 0 );
      story = World::Quest( gate.quest - 65536, gate.unlock - 1, 0 );
      duties.onQuest( *pStory, story );
      if( duties.isUnlocked( gate.content ) || duties.complete( *pStory, gate.content ) )
        return false;
      story.setSeq( gate.unlock );
      duties.onQuest( *pStory, story );
      if( !duties.isUnlocked( gate.content ) || !duties.complete( *pStory, gate.content ) ||
          story.getSeq() != gate.clear || pStory->getPrevTerritoryTypeId() != gate.territory )
        return false;
      story.setSeq( gate.unlock );
      if( duties.complete( *pStory, gate.content ) || story.getSeq() != gate.clear )
        return false;
    }
    Logger::info( "ARR finale unlocks, first and repeated clears and return points passed" );
    auto& hive = pStory->getQuestByIndex( 0 );
    hive = World::Quest( 67152 - 65536, 2, 0 );
    duties.onQuest( *pStory, hive );
    if( duties.isUnlocked( 20031 ) )
      return false;
    hive.setSeq( 3 );
    duties.onQuest( *pStory, hive );
    if( !duties.isUnlocked( 20031 ) || duties.complete( *pStory, 20004 ) || hive.getSeq() != 3 ||
        !duties.complete( *pStory, 20031 ) || hive.getSeq() != 4 || pStory->getPrevTerritoryTypeId() != 398 )
      return false;
    Logger::info( "Hard primal attunements, Good Intentions clear requirements and Ravana return passed" );
    for( auto id : { 65591, 65592, 65974, 65975, 66603, 66615, 66621, 65596, 65756,
                     66216, 66217, 66218, 66219, 66220, 66221, 66236, 66237, 66238,
                     66260, 66276, 66050, 66318, 66337, 66347, 66368, 66393 } )
      if( !scripts.getNativeScriptHandler().getScript< ScriptAPI::QuestScript >( id ) )
        return false;

    if( !testBattleLeves( zone ) )
      return false;
    {
      // With a Little Elbow Grease and You Can't Take It with You share one NPC.
      auto player = Entity::make_Player();
      player->setId( 0x10000003 );
      player->setTerritoryId( zone.getGuId() );
      player->setTerritoryTypeId( 145 );
      auto& maps = Common::Service< Manager::MapMgr >::ref();
      using Map = Manager::MapMgr;
      auto count = []( const Map::EventSet& markers, uint32_t id, uint32_t layout, uint32_t icon ) {
        return std::count_if( markers.begin(), markers.end(), [&]( const auto& entry ) {
          return entry.handlerId == id && entry.layoutId == layout && entry.iconId == icon;
        } );
      };
      player->updateQuest( World::Quest( 871, 255, 0 ) );
      World::Quest story( 872, 1, 0 );
      player->setTerritoryTypeId( 131 );
      for( auto first : { 1, 2 } )
      {
        story.setUI8F( 0 );
        player->updateQuest( story );
        auto both = maps.getMarkers( *player, Map::All );
        if( count( both, 66408, 4264464, 71003 ) != 1 || count( both, 66408, 3862196, 71003 ) != 1 )
          return false;
        story.setBitFlag8( first, true );
        player->updateQuest( story );
        auto remaining = maps.getMarkers( *player, Map::Quest );
        if( count( remaining, 66408, 4264464, 71003 ) != ( first == 2 ) ||
            count( remaining, 66408, 3862196, 71003 ) != ( first == 1 ) )
          return false;
      }
      player->setTerritoryTypeId( 145 );
      story.setUI8F( 0 );
      story.setSeq( 2 );
      story.setUI8B( 0x11 );
      player->updateQuest( story );
      for( auto mode : { Map::All, Map::Quest, Map::QuestCompletion } )
      {
        const auto markers = maps.getMarkers( *player, mode );
        if( count( markers, 66407, 4248257, 71005 ) != 1 || count( markers, 66408, 4248257, 71003 ) != 1 ||
            count( markers, 66408, 4248257, 71001 ) )
          return false;
      }
      player->setTerritoryTypeId( 131 );
      if( count( maps.getMarkers( *player, Map::All ), 66408, 4248257, 71003 ) )
        return false;
      player->setTerritoryTypeId( 145 );
      story.setSeq( 255 );
      player->updateQuest( story );
      const auto moved = maps.getMarkers( *player, Map::Quest );
      if( count( moved, 66408, 4248257, 71003 ) || count( moved, 66408, 4100772, 71005 ) != 1 )
        return false;
      player->removeQuest( 872 );
      player->removeQuest( 871 );
      if( count( maps.getMarkers( *player, Map::Quest ), 66408, 4100772, 71005 ) )
        return false;
      Logger::info( "Shared Eastern Thanalan quest markers, zone change, turn-in and removal passed" );
    }
    // emote_quest accepts slot 10 with all five tracker entries occupied.
    QuestTracker tracking;
    for( auto index : { 2, 0, 6, 8, 9, 10 } )
      tracking.add( index );
    if( tracking.visible != std::array< int16_t, 5 >{ 0, 6, 8, 9, 10 } )
      return false;
    auto saved = tracking.save();
    QuestTracker legacy;
    legacy.restore( saved.data(), 10, []( auto ) { return true; } );
    if( legacy.visible != tracking.visible || !legacy.displaced.empty() )
      return false;
    tracking.restore( saved.data(), saved.size(), []( auto ) { return true; } );
    tracking.remove( 10 );
    if( tracking.visible != std::array< int16_t, 5 >{ 2, 0, 6, 8, 9 } )
      return false;
    tracking.add( 10 );
    tracking.add( 11 );
    saved = tracking.save();
    tracking.restore( saved.data(), saved.size(), []( auto slot ) { return slot != 11; } );
    if( tracking.displaced != std::vector< int16_t >{ 2 } )
      return false;
    tracking.remove( 2 );
    tracking.remove( 6 );
    if( tracking.visible != std::array< int16_t, 5 >{ 0, 8, 9, 10, -1 } )
      return false;
    auto pPlayer = Entity::make_Player();
    pPlayer->setId( 0x10000001 );
    pPlayer->setTerritoryId( zone.getGuId() );
    pPlayer->setTerritoryTypeId( zone.getTerritoryTypeId() );
    pPlayer->setHp( 100 );

    if( pPlayer->hasQuest( 0 ) || pPlayer->getQuestTracking( 0 ) != -1 )
      return false;

    // Seed the slot in memory and decline the reward to avoid inserting or deleting a saved quest.
    auto& quest = pPlayer->getQuestByIndex( 0 );
    auto interact = [ & ]( uint32_t actor, uint16_t scene, uint32_t result = 0, uint8_t error = 0 ) {
      const uint32_t eventId = 0x10000 | quest.getId();
      events.eventStart( *pPlayer, actor, eventId, Event::EventHandler::Talk, 0, 0 );
      if( !scripts.onTalk( *pPlayer, actor, eventId ) )
        return false;
      if( auto pAction = pPlayer->getCurrentAction() )
      {
        pAction->execute();
        pPlayer->setCurrentAction( nullptr );
      }
      const auto pEvent = pPlayer->getEvent( eventId );
      const bool played = pEvent && pEvent->hasPlayedScene();
      if( played )
      {
        if( !pEvent->acceptsReturn( scene ) )
        {
          Logger::error( "Unexpected scene for quest {} (expected {})", eventId, scene );
          return false;
        }
        events.handleReturnEventScene( *pPlayer, eventId, scene, error, 1, { result } );
        if( !error )
          recordCoverage( eventId, Coverage::Interaction );
      }
      else
        events.checkEvent( *pPlayer, eventId );
      return played;
    };
    // Kicking the Hornet's Nest. Interrupted dialogue must leave /me available.
    {
      constexpr uint32_t id = 65792, pfarmurl = 3995609, momodi = 3146810;
      quest = World::Quest( static_cast< uint16_t >( id ), 2, 0 );
      auto challenge = [&]( uint8_t error ) {
        events.eventStart( *pPlayer, pfarmurl, id, Event::EventHandler::Emote, 0, 23 );
        scripts.onEmote( *pPlayer, pfarmurl, id, 23 );
        const auto event = pPlayer->getEvent( id );
        if( !event || !event->isCutscene() || !event->acceptsReturn( 18 ) )
          return false;
        events.handleReturnEventScene( *pPlayer, id, 18, error, 0, {} );
        return !pPlayer->getEventCount();
      };
      if( !challenge( Common::EVENT_SCENE_ERROR_BEFORE_PLAY ) || quest.getSeq() != 2 ||
          !challenge( Common::EVENT_SCENE_SUCCESS ) || quest.getSeq() != 3 ||
          !interact( momodi, 26 ) || quest.getSeq() != 4 )
        return false;
    }
    // Underneath the Sultantree. An aborted turn-in cannot accept a reward.
    quest = World::Quest( 550, 255, 0 );
    if( !interact( 3970164, 6, 1, Common::EVENT_SCENE_ERROR_CLIENT_ABORT ) || quest.getSeq() != 255 ||
        !interact( 3970164, 6 ) || quest.getSeq() != 255 || pPlayer->getEventCount() )
      return false;
    Logger::info( "Pfarmurl cutscene retry, Momodi dialogue and Papashan turn-in cancellation passed" );

    // No Lady Is an Island. An interrupted search must leave the gil available.
    constexpr uint32_t gilQuest = 65932;
    auto gilScript = scripts.getNativeScriptHandler().getScript< ScriptAPI::QuestScript >( gilQuest );
    if( !gilScript )
      return false;
    quest = World::Quest( 396, 1, 0 );
    uint8_t collected = 0;
    for( auto object : { 2000695u, 2000696u, 2000697u, 2001089u, 2001090u } )
    {
      auto search = [ & ] {
        events.eventStart( *pPlayer, object, gilQuest, Event::EventHandler::Talk, 0, 0 );
        gilScript->onTalk( quest, *pPlayer, object );
        events.checkEvent( *pPlayer, gilQuest );
        return pPlayer->getCurrentAction();
      };
      auto action = search();
      if( !action || action->getId() != 1 || action->getCastTime() != 2000 ||
          !pPlayer->getEvent( gilQuest ) || !pPlayer->getEvent( gilQuest )->isEventAction() )
        return false;
      action->interrupt();
      pPlayer->setCurrentAction( nullptr );
      if( pPlayer->getEventCount() || quest.getUI8AL() != collected )
        return false;
      action = search();
      if( !action )
        return false;
      action->execute();
      pPlayer->setCurrentAction( nullptr );
      const uint16_t scene = 1 + 3 * collected;
      for( auto id : { scene, static_cast< uint16_t >( scene + 1 ) } )
      {
        if( !pPlayer->getEvent( gilQuest ) || !pPlayer->getEvent( gilQuest )->acceptsReturn( id ) )
          return false;
        events.handleReturnEventScene( *pPlayer, gilQuest, id, 0, 0, {} );
      }
      ++collected;
      if( quest.getUI8AL() != collected || !quest.getBitFlag8( collected ) || search() || pPlayer->getEventCount() )
        return false;
    }
    if( quest.getSeq() != 255 || quest.getUI8BH() != 5 )
      return false;
    Logger::info( "Coliseum gil search, interruption, duplicate and all five pickups passed" );

    // Disorderly Conduct. Roger's scene 5 trades four event items from BH,
    // independently of the journal count in AL. No reload between orders.
    quest = World::Quest( 65860 - 65536, 1, 0 );
    if( !interact( 2464393, 3, 0, Common::EVENT_SCENE_ERROR_USER_CANCEL ) ||
        quest.getUI8AL() || quest.getUI8BH() || !interact( 2464393, 3 ) ||
        interact( 2464393, 3 ) || quest.getUI8AL() != 1 || quest.getUI8BH() != 1 ||
        !interact( 2464389, 1 ) || !interact( 2464398, 4 ) || quest.getSeq() != 1 ||
        !interact( 2464390, 2 ) || quest.getSeq() != 255 || quest.getUI8AL() != 4 ||
        quest.getClientQuestData().b.UI8BH != 4 || !interact( 2494901, 5, 0 ) ||
        quest.getUI8BH() != 4 || !interact( 2494901, 5, 1 ) )
      return false;
    auto rogerTrade = pPlayer->getEvent( 65860 );
    if( !rogerTrade || !rogerTrade->acceptsReturn( 100 ) )
      return false;
    events.handleReturnEventScene( *pPlayer, 65860, 100, Common::EVENT_SCENE_ERROR_USER_CANCEL, 1, { 1 } );
    if( quest.getSeq() != 255 || quest.getUI8BH() != 4 || pPlayer->isQuestCompleted( 65860 ) )
      return false;
    quest.setUI8BH( 1 ); // Save from the old script.
    Common::Service< Manager::QuestMgr >::ref().sendQuestsInfo( *pPlayer );
    if( quest.getClientQuestData().b.UI8BH != 4 || !interact( 2494901, 5, 1 ) ||
        !pPlayer->getEvent( 65860 ) || !pPlayer->getEvent( 65860 )->acceptsReturn( 100 ) )
      return false;
    events.handleReturnEventScene( *pPlayer, 65860, 100, 0, 2, { 0, 0 } );
    Logger::info( "Disorderly Conduct orders, retry and saved trade quantity passed" );

    // Repeated visits to one informant must not substitute for the other two.
    quest = World::Quest( 67255 - 65536, 1, 0 );
    if( !interact( 5889925, 2 ) || quest.getSeq() != 2 || !interact( 4256958, 5 ) ||
        interact( 4256958, 5 ) || !interact( 3656570, 9 ) || quest.getSeq() != 2 ||
        !interact( 4334137, 7 ) || quest.getSeq() != 3 || interact( 5889858, 25 ) )
      return false;
    quest = World::Quest( 67532 - 65536, 1, 0 );
    if( !interact( 5871986, 2 ) || quest.getSeq() != 255 || !interact( 5876299, 3 ) ||
        quest.getSeq() != 255 )
      return false;
    quest = World::Quest( 67179 - 65536, 1, 0 );
    if( !interact( 5859509, 2 ) || !interact( 5859625, 6 ) || quest.getSeq() != 2 )
      return false;
    quest = World::Quest( 67260 - 65536, 255, 0 );
    if( !interact( 4254719, 2 ) || quest.getSeq() != 255 || pPlayer->getEvent( 67260 ) )
      return false;
    // Resolve the actual field layouts and decline each solo battle twice.
    struct BattlePrompt
    {
      uint32_t questId;
      uint8_t sequence;
      uint32_t layout;
      uint16_t scene;
    };
    for( const auto& prompt : { BattlePrompt{ 66620, 1, 4307312, 3 }, BattlePrompt{ 67175, 4, 5864722, 14 },
                                BattlePrompt{ 67193, 1, 5860084, 4 }, BattlePrompt{ 67256, 2, 5889990, 3 },
                                BattlePrompt{ 67261, 4, 5890302, 13 }, BattlePrompt{ 67218, 5, 5854900, 15 },
                                BattlePrompt{ 66612, 1, 4308610, 3 }, BattlePrompt{ 66992, 2, 4759661, 4 },
                                BattlePrompt{ 65624, 3, 5041818, 6 }, BattlePrompt{ 67124, 1, 5856593, 3 },
                                BattlePrompt{ 67131, 3, 5857993, 6 }, BattlePrompt{ 67133, 3, 5853398, 10 },
                                BattlePrompt{ 67137, 1, 5852835, 8 }, BattlePrompt{ 67142, 1, 5789885, 5 } } )
    {
      quest = World::Quest( static_cast< uint16_t >( prompt.questId ), prompt.sequence, 0 );
      for( int attempt = 0; attempt < 2; ++attempt )
      {
        const bool prelude = prompt.questId == 67218;
        if( !interact( prompt.layout, prelude ? 14 : prompt.scene ) )
        {
          Logger::error( "Missing quest {} prompt at layout {}", prompt.questId, prompt.layout );
          return false;
        }
        if( prelude )
        {
          auto event = pPlayer->getEvent( prompt.questId );
          if( !event || !event->acceptsReturn( prompt.scene ) )
            return false;
          events.handleReturnEventScene( *pPlayer, prompt.questId, prompt.scene, 0, 1, { 0 } );
        }
        if( quest.getSeq() != prompt.sequence || pPlayer->getEvent( prompt.questId ) )
          return false;
      }
    }
    quest = World::Quest( 1644, 1, 0 );
    const auto oldPosition = pPlayer->getPos();
    const auto oldTerritory = pPlayer->getTerritoryTypeId();
    auto lookout = [ & ]( uint8_t emote, uint16_t scene ) {
      events.eventStart( *pPlayer, pPlayer->getId(), 67180, Event::EventHandler::Emote, 0, emote );
      scripts.onEmote( *pPlayer, pPlayer->getId(), 67180, emote );
      events.checkEvent( *pPlayer, 67180 );
      auto event = pPlayer->getEvent( 67180 );
      if( !scene )
        return !event;
      if( !event || !event->acceptsReturn( scene ) )
      {
        Logger::error( "Familiar Faces expected lookout scene {}", scene );
        return false;
      }
      events.handleReturnEventScene( *pPlayer, 67180, scene, 0, 1, { 0 } );
      return !pPlayer->getEvent( 67180 );
    };
    pPlayer->setTerritoryTypeId( 401 );
    pPlayer->setPos( { -704.988f, -61.014f, 113.623f } );
    if( !lookout( 11, 0 ) || !lookout( 22, 4 ) || quest.getSeq() != 2 || !lookout( 22, 0 ) )
      return false;
    pPlayer->setPos( { -761.805f, -37.771f, 77.626f } );
    if( !lookout( 22, 10 ) || quest.getSeq() != 2 )
      return false;
    pPlayer->setTerritoryTypeId( oldTerritory );
    pPlayer->setPos( oldPosition );
    quest = World::Quest( 1720, 3, 0 );
    if( !interact( 5890011, 15 ) || quest.getSeq() != 255 )
      return false;
    quest = World::Quest( 1725, 5, 0 );
    if( !interact( 5890308, 21 ) || quest.getSeq() != 6 || !interact( 5890308, 24 ) || quest.getSeq() != 255 )
      return false;
    quest = World::Quest( 1657, 2, 0 );
    if( !interact( 5860088, 7 ) || quest.getSeq() != 255 )
      return false;
    Logger::info( "Recorded solo battle prompts, retries and field follow-ups passed" );

    // Leia's Legacy reuses the first interview bit for Kuplu Kopo before and after the battle.
    quest = World::Quest( 161, 1, 0 );
    if( !interact( 1146387, 3 ) || !interact( 1146387, 3 ) || quest.getUI8AL() != 1 ||
        !interact( 1146378, 1 ) || !quest.getBitFlag8( 1 ) || !quest.getBitFlag8( 3 ) ||
        !interact( 1146385, 2, 0, Common::EVENT_SCENE_ERROR_USER_CANCEL ) || quest.getSeq() != 1 ||
        !interact( 1146385, 2 ) || quest.getSeq() != 2 || quest.getUI8AL() || quest.getUI8F() ||
        !interact( 1145877, 4 ) || quest.getSeq() != 3 || quest.getBitFlag8( 1 ) ||
        !interact( 3857282, 5 ) || quest.getSeq() != 3 || quest.getBitFlag8( 1 ) )
      return false;
    Logger::info( "Leia's Legacy interviews, Kuplu Kopo marker and battle prompt retry passed" );

    // Quest object interactions must be retryable after cancellation and inert after a clear.
    struct Entrance {
      uint16_t questId;
      uint32_t layout;
      uint32_t content;
      uint8_t cleared;
    };
    for( const auto& entry : { Entrance{ 801, 4273865, 6, 3 }, Entrance{ 857, 4293686, 20002, 255 } } )
    {
      quest = World::Quest( entry.questId, 1, 0 );
      auto& progress = pPlayer->getDutyProgress();
      if( !interact( entry.layout, 3, 0, Common::EVENT_SCENE_ERROR_USER_CANCEL ) ||
          quest.getSeq() != 1 || progress.isUnlocked( entry.content ) ||
          !interact( entry.layout, 3 ) || quest.getSeq() != 2 || !progress.isUnlocked( entry.content ) ||
          !progress.complete( *pPlayer, entry.content ) || quest.getSeq() != entry.cleared ||
          interact( entry.layout, 3 ) || quest.getSeq() != entry.cleared )
      {
        Logger::error( "Duty quest {} failed at layout {} (base {}, sequence {})", entry.questId, entry.layout,
                       events.getActorBaseId( entry.layout ), quest.getSeq() );
        return false;
      }
    }
    Logger::info( "Duty entrance cancellation, retry, clear and replay checks passed" );
    auto kill = [ & ]( uint32_t base, uint32_t name, uint8_t count, uint32_t layout = 0 ) {
      auto pInfo = std::make_shared< Common::BNpcCacheEntry >();
      pInfo->instanceId = layout;
      pInfo->BaseId = base;
      pInfo->NameId = name;
      pInfo->Level = 10;
      auto pEnemy = std::make_shared< Entity::BNpc >( 0x4ffffffe, pInfo, zone, 100, Common::Enemy );
      for( uint8_t i = 0; i < count; ++i )
        scripts.onBNpcKill( { *pPlayer, *pEnemy } );
    };

    // Way of the Conjurer. Back-to-back kills and surplus kills in every order.
    std::array< uint32_t, 3 > monsters{ 37, 47, 49 };
    do
    {
      quest = World::Quest( 22, 1, 0 );
      kill( 37, 37, 1 );
      if( quest.getUI8AL() ) return false;
      quest.setSeq( 2 );
      kill( monsters[ 0 ], monsters[ 0 ], 5 );
      kill( monsters[ 1 ], monsters[ 1 ], 4 );
      kill( monsters[ 2 ], monsters[ 2 ], 2 );
      if( quest.getSeq() != 2 || quest.getUI8AL() + quest.getUI8BH() + quest.getUI8BL() != 8 )
        return false;
      kill( monsters[ 2 ], monsters[ 2 ], 2 );
      if( quest.getSeq() != 255 || quest.getUI8AL() || quest.getUI8BH() || quest.getUI8BL() )
        return false;
    } while( std::next_permutation( monsters.begin(), monsters.end() ) );
    quest = World::Quest( 22, 2, 0 );
    quest.setUI8AL( 4 );
    quest.setUI8BH( 2 );
    quest.setUI8BL( 5 );
    Common::Service< Manager::QuestMgr >::ref().sendQuestsInfo( *pPlayer );
    if( quest.getSeq() != 2 || quest.getUI8AL() != 3 || quest.getUI8BH() != 2 || quest.getUI8BL() != 3 )
      return false;
    quest.setUI8BH( 3 );
    quest.setUI8AL( 4 );
    Common::Service< Manager::QuestMgr >::ref().sendQuestsInfo( *pPlayer );
    if( quest.getSeq() != 255 ) return false;
    Logger::info( "Conjurer starter kill orders, surplus kills and save recovery passed" );

    // Each Archer objective must reach its own quota. Check every kill order,
    // a full four-bit rollover worth of extras, and replay after transition.
    for( const uint16_t id : { 21, 219 } )
    {
      const uint8_t stage = id == 21 ? 2 : 1;
      do
      {
        quest = World::Quest( id, stage, 1 );
        for( auto name : monsters )
          kill( 1, name, 2 );
        kill( 1, monsters[ 0 ], 17 );
        kill( 1, monsters[ 1 ], 2 );
        if( quest.getSeq() != stage || quest.getUI8AL() + quest.getUI8BH() + quest.getUI8BL() != 8 )
        {
          Logger::error( "Archer quest {} advanced early or overcounted a group", id );
          return false;
        }
        kill( 1, monsters[ 2 ], 1 );
        const auto done = quest;
        kill( 1, monsters[ 2 ], 1 );
        if( quest != done || quest.getSeq() != 255 ) return false;

        quest = World::Quest( id, stage, 1 );
        quest.setUI8AL( 4 );
        quest.setUI8BH( 3 );
        quest.setUI8BL( 5 );
        Common::Service< Manager::QuestMgr >::ref().sendQuestsInfo( *pPlayer );
        if( quest != done ) return false;
      } while( std::next_permutation( monsters.begin(), monsters.end() ) );
    }

    struct ArcherHunt { uint16_t id; uint8_t stage, next; uint32_t first, second; };
    for( auto hunt : { ArcherHunt{ 46, 3, 255, 5, 32 }, ArcherHunt{ 67, 4, 5, 39, 12 },
                       ArcherHunt{ 134, 4, 5, 39, 12 } } )
    {
      for( int order = 0; order < 2; ++order )
      {
        std::swap( hunt.first, hunt.second );
        quest = World::Quest( hunt.id, hunt.stage - 1, 1 );
        kill( 1, hunt.first, 1 );
        if( quest.getUI8AL() || quest.getUI8BH() ) return false;
        quest.setSeq( hunt.stage );
        kill( 1, hunt.first, 9 );
        kill( 1, hunt.second, 7 );
        if( quest.getSeq() != hunt.stage || quest.getUI8AL() + quest.getUI8BH() != 15 )
          return false;
        kill( 1, hunt.second, 1 );
        const auto done = quest;
        kill( 1, hunt.first, 2 );
        if( quest != done || quest.getSeq() != hunt.next ) return false;

        quest = World::Quest( hunt.id, hunt.stage, 1 );
        quest.setUI8AL( 9 );
        quest.setUI8BH( 7 );
        Common::Service< Manager::QuestMgr >::ref().sendQuestsInfo( *pPlayer );
        if( quest.getUI8AL() != 8 || quest.getUI8BH() != 7 || quest.getSeq() != hunt.stage ) return false;
        quest.setUI8BH( 10 );
        Common::Service< Manager::QuestMgr >::ref().sendQuestsInfo( *pPlayer );
        if( quest != done ) return false;
      }
    }

    for( const uint16_t id : { 1003, 1046 } )
    {
      const bool dressed = id == 1003;
      quest = World::Quest( id, 1, 1 );
      kill( 62, 1, 16 );
      const auto other = dressed ? 55 : 200;
      kill( other, 1, 2 );
      if( quest.getSeq() != 1 || ( dressed ? quest.getUI8BL() : quest.getUI8BH() ) != 3 ) return false;
      kill( other, 1, 1 );
      const auto done = quest;
      if( quest.getSeq() != ( dressed ? 2 : 255 ) ) return false;
      if( dressed ) quest.setSeq( 3 );
      const auto later = quest;
      kill( 64, 1, 1 );
      if( quest != later ) return false;

      quest = World::Quest( id, 1, 1 );
      if( dressed )
      {
        quest.setUI8BL( 4 );
        quest.setUI8CH( 3 );
      }
      else
      {
        quest.setUI8BH( 4 );
        quest.setUI8AL( 3 );
      }
      Common::Service< Manager::QuestMgr >::ref().sendQuestsInfo( *pPlayer );
      if( quest != done ) return false;
    }
    Logger::info( "Multi-target hunt quotas, stage transitions and login recovery passed" );

    // A kill before or after a hunt must not change its item or scene counters.
    struct HuntStage
    {
      uint16_t id;
      uint8_t stage;
      uint32_t enemy;
      uint32_t layout = 0;
    };
    constexpr HuntStage hunts[] = {
      { 453, 2, 347 }, { 454, 1, 347 }, { 346, 1, 351 }, { 253, 2, 351 }, { 286, 1, 351 }, { 104, 1, 338 },
      { 711, 2, 38 }, { 714, 1, 16 }, { 973, 1, 115 }, { 1010, 1, 15 }, { 1039, 1, 173 }, { 1045, 1, 182 },
      { 122, 2, 563 }, { 661, 1, 417 }, { 305, 1, 294 }, { 571, 1, 49 }, { 572, 1, 351 }, { 163, 1, 205 },
      { 708, 3, 1, 4269923 }, { 986, 1, 1, 4301976 }, { 713, 1, 1, 4277274 }, { 766, 1, 1, 4278211 },
      { 803, 2, 1, 4287003 }, { 982, 2, 1, 4301775 }, { 381, 1, 1, 3838969 }, { 127, 1, 1, 2114368 },
      { 1038, 1, 1, 4301884 }, { 1001, 1, 1, 4300120 }
    };
    for( const auto& hunt : hunts )
    {
      for( const auto stage : { hunt.stage - 1, static_cast< int >( hunt.stage ), 255 } )
      {
        quest = World::Quest( hunt.id, stage, 0 );
        const auto before = quest;
        kill( hunt.enemy, hunt.enemy, 1, hunt.layout );
        if( ( quest != before ) != ( stage == hunt.stage ) )
        {
          Logger::error( "Unexpected kill credit for quest {} at stage {}", hunt.id, stage );
          return false;
        }
      }
    }

    // One completed encounter must not count for the remaining sites.
    quest = World::Quest( 1001, 1, 0 );
    for( auto layout : { 4300120, 4300124, 4300125, 4300125, 4300128, 4300128 } )
      kill( 1, 1, 1, layout );
    if( quest.getUI8AH() != 2 || quest.getUI8CH() != 3 || quest.getUI8CL() != 1 ) return false;
    quest = World::Quest( 127, 1, 0 );
    kill( 1, 1, 3, 2114368 );
    if( quest.getUI8AH() != 1 || quest.getSeq() != 1 ) return false;
    kill( 1, 1, 1, 2114369 );
    kill( 1, 1, 1, 2114370 );
    if( quest.getSeq() != 255 ) return false;
    Logger::info( "Hunt stage isolation and duplicate encounter credit passed" );

    // Soil Despoilers. A lethal Thunder tick removes pending debuffs and shifts later slots.
    quest = World::Quest( 130, 1, 0 );
    kill( 32, 32, 2 );
    auto pInfo = std::make_shared< Common::BNpcCacheEntry >();
    pInfo->BaseId = 32;
    pInfo->NameId = 32;
    pInfo->Level = 10;
    auto pMicrochu = std::make_shared< Entity::BNpc >( 0x4ffffffd, pInfo, zone, 1, Common::Enemy );
    auto pSource = std::make_shared< Entity::BNpc >( 0x4ffffffc, pInfo, zone, 100, Common::Friendly );
    pMicrochu->addStatusEffect( StatusEffect::make_StatusEffect( Action::ThunderStatus, pSource, pMicrochu, 18000, 3000 ) );

    StatusEffect::StatusEffectPtr pPending;
    // Aero and Bio use the action table's RemoveOnDeath flag.
    for( const auto actionId : { 121, 164 } )
    {
      const auto& statuses = Action::ActionLut::getEntry( actionId ).statuses.target;
      if( statuses.empty() )
        return false;
      const auto& status = statuses.front();
      pPending = StatusEffect::make_StatusEffect( status.id, pSource, pMicrochu, status.duration,
                                                 status.modifiers, status.flag, 3000 );
      pMicrochu->addStatusEffect( pPending );
    }
    auto pSurvivor = StatusEffect::make_StatusEffect( Action::VenomousBiteStatus, pSource, pMicrochu, 18000, 3000 );
    pMicrochu->addStatusEffect( pSurvivor );
    const auto previousTick = Common::Util::getTimeMs() - 3000;
    for( const auto& [ slot, pEffect ] : pMicrochu->getStatusEffectMap() )
      pEffect->setLastTick( previousTick );
    pMicrochu->updateStatusEffects();
    if( pMicrochu->isAlive() || !pPending || pPending->getLastTickMs() != previousTick || pMicrochu->getStatusEffectMap().size() != 2 ||
        pSurvivor->getSlot() != 1 || pSurvivor->getLastTickMs() == previousTick )
    {
      Logger::error( "Lethal status tick left HP {}, slot {}, effects {}", pMicrochu->getHp(),
                     pSurvivor->getSlot(), pMicrochu->getStatusEffectMap().size() );
      return false;
    }
    pMicrochu->removeStatusEffectById( { Action::ThunderStatus, Action::VenomousBiteStatus } );
    scripts.onBNpcKill( { *pPlayer, *pMicrochu } );
    if( quest.getUI8AL() != 3 )
      return false;
    Logger::info( "Soil Despoilers lethal damage over time, status removal and kill credit passed" );

    constexpr uint32_t blade = 4202446;
    constexpr uint32_t galfrid = 1145504;
    quest = World::Quest( 445, 3, 0 );
    if( interact( galfrid, 9 ) || quest.getUI8BH() )
      return false;
    events.eventStart( *pPlayer, blade, 65981, Event::EventHandler::Talk, 0, 0 );
    if( !scripts.onTalk( *pPlayer, blade, 65981 ) || !pPlayer->getCurrentAction() )
      return false;
    pPlayer->getCurrentAction()->interrupt();
    pPlayer->setCurrentAction( nullptr );
    if( quest.getSeq() != 3 || quest.getUI8BH() || pPlayer->getEvent( 65981 ) )
      return false;

    interact( blade, 6 );
    if( quest.getSeq() != 255 || quest.getUI8BH() != 1 || pPlayer->getEvent( 65981 ) ||
        !interact( galfrid, 9 ) || pPlayer->getEvent( 65981 ) || quest.getUI8BH() != 1 )
      return false;

    // A previous pickup may have saved only the hand-in sequence.
    quest.setUI8BH( 0 );
    if( !interact( galfrid, 9, 1 ) || quest.getUI8BH() != 1 || !pPlayer->getEvent( 65981 ) )
      return false;
    events.handleReturnEventScene( *pPlayer, 65981, 10, 0, 1, { 0 } );
    if( quest.getSeq() != 255 || quest.getUI8BH() != 1 || pPlayer->getEventCount() )
      return false;
    Logger::info( "Magicked Blade interruption, pickup, hand-in and saved quest recovery passed" );
    quest = World::Quest();
    constexpr uint32_t jillian = 1141271;
    constexpr uint32_t ywain = 1141274;
    const auto previousClass = pPlayer->getClass();
    pPlayer->setClassJob( Common::ClassJob::Archer );
    quest = World::Quest( 180, 0, 0 );
    if( !interact( jillian, 0, 1 ) || pPlayer->isQuestCompleted( 180 ) )
      return false;
    quest = World::Quest( 132, 0, 0 );
    if( !interact( jillian, 0, 1 ) || quest.getSeq() != 255 || !interact( ywain, 1 ) || pPlayer->isClassJobUnlocked( Common::ClassJob::Lancer ) )
      return false;

    pPlayer->setClassJob( Common::ClassJob::Lancer );
    for( uint16_t questId : { 23, 218 } )
    {
      const bool starter = questId == 23;
      const uint32_t giver = starter ? jillian : ywain;
      quest = World::Quest( questId, 0, 0 );
      if( !interact( giver, 0 ) || quest.getSeq() || !interact( giver, 0, 1 ) || quest.getSeq() != 1 )
        return false;
      if( starter )
      {
        // The 3.3 client sends no result on cancellation. Unused packet
        // slots can still contain data, including an apparent Yes.
        const uint32_t eventId = 0x10000 | questId;
        events.eventStart( *pPlayer, ywain, eventId, Event::EventHandler::Talk, 0, 0 );
        if( !scripts.onTalk( *pPlayer, ywain, eventId ) || !pPlayer->getEvent( eventId ) ||
            !pPlayer->getEvent( eventId )->isCutscene() )
          return false;
        events.handleReturnEventScene( *pPlayer, eventId, 1, Common::EVENT_SCENE_ERROR_USER_CANCEL, 0, { 1, 0 } );
        if( quest.getSeq() != 1 || pPlayer->getEvent( eventId ) || !interact( ywain, 1, 0 ) || quest.getSeq() != 1 )
          return false;
        kill( 37, 37, 1 );
        if( quest.getUI8AL() || !interact( ywain, 1, 1 ) || quest.getSeq() != 2 )
          return false;
      }
      kill( 37, 37, 5 );
      kill( 49, 49, 2 );
      kill( 47, 47, 3 );
      if( quest.getSeq() != ( starter ? 2 : 1 ) || quest.getUI8AL() != 3 || quest.getUI8BH() != 2 || quest.getUI8BL() != 3 )
        return false;
      kill( 49, 49, 1 );
      if( quest.getSeq() != 255 || !interact( ywain, starter ? 2 : 1 ) || quest.getSeq() != 255 || pPlayer->getEventCount() )
        return false;
    }
    pPlayer->setClassJob( previousClass );
    Logger::info( "Lancer guild introductions, training counters and reward cancellation passed" );

    // Lance of Destiny uses the base ID for kills and UI8BH for the trade stack.
    quest = World::Quest( 56, 2, 0 );
    pPlayer->setClassJob( Common::ClassJob::Lancer );
    kill( 15, 16, 1 );
    if( quest.getUI8BH() || !interact( ywain, 5 ) || quest.getSeq() != 3 )
      return false;
    pPlayer->setClassJob( Common::ClassJob::Archer );
    kill( 15, 16, 1 );
    pPlayer->setClassJob( Common::ClassJob::Lancer );
    kill( 16, 15, 1 );
    if( quest.getUI8BH() )
      return false;
    kill( 15, 16, 9 );
    if( quest.getSeq() != 3 || quest.getUI8BH() != 9 )
      return false;
    kill( 15, 16, 2 );
    if( quest.getSeq() != 4 || quest.getUI8BH() != 10 ||
        !interact( 2263090, 6, 0 ) || quest.getSeq() != 4 || quest.getUI8BH() != 10 ||
        !interact( 2263090, 6, 1 ) || quest.getSeq() != 5 || quest.getUI8BH() || pPlayer->getEventCount() )
      return false;
    pPlayer->setClassJob( previousClass );
    Logger::info( "Lance of Destiny wild boar credit, ten tusks and trade retry passed" );

    struct Delivery {
      uint16_t questId;
      uint32_t giver;
      uint32_t recipient;
      uint32_t enemy;
      uint8_t required;
    };
    const Delivery deliveries[] =
            {
                    { 98, 1146918, 1146918, 32, 4 },
                    { 128, 1145504, 1145816, 43, 8 },
                    { 156, 1145876, 1145876, 22, 6 },
                    { 157, 1145877, 1145877, 10, 6 },
    };
    for( const auto& delivery : deliveries )
    {
      quest = World::Quest( delivery.questId, 0, 0 );
      if( !interact( delivery.giver, 0, 1 ) || quest.getSeq() != 1 )
        return false;
      kill( delivery.enemy, delivery.enemy, delivery.required - 1 );
      if( quest.getSeq() != 1 || quest.getUI8AL() != delivery.required - 1 || quest.getUI8BH() != quest.getUI8AL() )
        return false;
      kill( delivery.enemy, delivery.enemy, 2 );
      if( quest.getSeq() != 255 || quest.getUI8BH() != delivery.required || quest.getUI8AL() ||
          !interact( delivery.recipient, 1, 1 ) || !pPlayer->getEvent( 0x10000 | delivery.questId ) )
        return false;
      events.handleReturnEventScene( *pPlayer, 0x10000 | delivery.questId, 100, 0, 1, { 0 } );
      if( quest.getSeq() != 255 || pPlayer->getEventCount() )
        return false;
    }
    // The old Eggs over Queasy script reached the reward with only the kill counter set.
    quest = World::Quest( 128, 255, 0 );
    quest.setUI8AL( 7 );
    if( !interact( 1145816, 1 ) || quest.getUI8BH() != 8 || quest.getUI8AL() || !pPlayer->getEvent( 65664 ) )
      return false;
    events.handleReturnEventScene( *pPlayer, 65664, 99, 0, 0, {} );
    Logger::info( "Gridania hunt deliveries, saved egg count and reward cancellation passed" );

    quest = World::Quest( 376, 1, 0 );
    const auto briefing = quest;
    kill( 771, 218, 4 );
    if( quest != briefing )
      return false;
    quest.setSeq( 2 );
    if( quest == briefing )
      return false;
    kill( 771, 218, 4 );
    if( quest.getSeq() != 255 )
      return false;

    auto pNorth = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByTypeId( 154 );
    if( !pNorth )
      return false;
    pPlayer->setTerritoryId( pNorth->getGuId() );
    pPlayer->setTerritoryTypeId( pNorth->getTerritoryTypeId() );

    auto& mapMgr = Common::Service< Manager::MapMgr >::ref();
    auto hasOffer = [ & ]( Manager::MapMgr::UpdateMode mode, uint32_t id, uint32_t layout ) {
      auto markers = mapMgr.getMarkers( *pPlayer, mode );
      return std::any_of( markers.begin(), markers.end(), [ & ]( const auto& marker ) {
        return marker.handlerId == id && marker.layoutId == layout && marker.iconId == 71021;
      } );
    };

    pPlayer->setClassJob( Common::ClassJob::Lancer );
    pPlayer->getClassArray().fill( 9 );
    if( !hasOffer( Manager::MapMgr::All, 65706, 1146890 ) || hasOffer( Manager::MapMgr::Quest, 65707, 1146890 ) )
    {
      Logger::error( "North Shroud initial map offers are incorrect" );
      return false;
    }
    pPlayer->updateQuestsCompleted( 0x10000 | 2218 );
    if( pPlayer->isQuestCompleted( 170 ) || !pPlayer->isQuestCompleted( 2218 ) )
      return false;
    pPlayer->removeQuestsCompleted( 2218 );
    pPlayer->updateQuestsCompleted( 170 );
    if( hasOffer( Manager::MapMgr::Quest, 65706, 1146890 ) || !hasOffer( Manager::MapMgr::Quest, 65707, 1146890 ) )
      return false;
    quest = World::Quest( 171, 1, 0 );
    if( hasOffer( Manager::MapMgr::All, 65707, 1146890 ) )
      return false;
    Logger::info( "North Shroud map offers, prerequisites and accepted quest removal passed" );

    constexpr uint32_t hyrstmill = 0x00120007;
    auto visit = [ & ]( uint32_t actor ) {
      events.eventStart( *pPlayer, actor, hyrstmill, Event::EventHandler::Talk, 0, 0 );
      scripts.onTalk( *pPlayer, actor, hyrstmill );
      const auto pEvent = pPlayer->getEvent( hyrstmill );
      const bool played = pEvent && pEvent->hasPlayedScene();
      if( played )
        events.handleReturnEventScene( *pPlayer, hyrstmill, 0, 0, 1, { 0 } );
      else
        events.checkEvent( *pPlayer, hyrstmill );
      return played;
    };
    if( !visit( 3841492 ) || pPlayer->getChocoboTaxiStands()[ 0 ] )
    {
      Logger::error( "Hyrstmill chocokeep low-level dialogue failed" );
      return false;
    }
    pPlayer->getClassArray().back() = 10;
    if( visit( 1146890 ) || pPlayer->getChocoboTaxiStands()[ 0 ] ||
        !visit( 3841492 ) || !visit( 3841492 ) || pPlayer->getChocoboTaxiStands()[ 0 ] != 0x80 ||
        pPlayer->registerChocoboTaxiStand( 7 ) || pPlayer->registerChocoboTaxiStand( 64 ) )
      return false;
    Network::Packets::WorldPackets::Server::PlayerSetupPacket setup( *pPlayer );
    if( setup.data().ChocoboTaxiStand[ 0 ] != 0x80 )
      return false;
    Logger::info( "Hyrstmill chocokeep level gate, NPC binding, repeat visit and login flags passed" );

    using Spawn = Network::Packets::WorldPackets::Server::FFXIVIpcPlayerSpawn;
    static_assert( offsetof( Spawn, OwnerId ) == 0x14 && offsetof( Spawn, TriggerId ) == 0x18 );
    static_assert( offsetof( Spawn, Flag ) == 0x90 );
    auto observer = Entity::make_Player();
    observer->setId( 0x10000002 );
    auto claimedOnSpawn = [ & ]( uint32_t layout, uint32_t trigger ) {
      auto enemy = pNorth->getActiveBNpcByLayoutIdAndTriggerOwner( layout, pPlayer->getId() );
      if( !enemy )
        return false;
      using namespace Network::Packets;
      using namespace Network::Packets::WorldPackets::Server;
      const auto party = pPlayer->getPartyId();
      for( const auto& viewer : { pPlayer, observer } )
      {
        std::vector< std::shared_ptr< FFXIVPacketBase > > packets;
        sendNpcSpawn( *enemy, *viewer, [&]( auto packet ) { packets.push_back( packet ); } );
        if( packets.size() != 2 )
          return false;
        auto create = std::dynamic_pointer_cast< NpcSpawnPacket >( packets[ 0 ] );
        auto claim = std::dynamic_pointer_cast< ZoneChannelPacket< FFXIVIpcFirstAttack > >( packets[ 1 ] );
        if( !create || !claim || create->getSourceActor() != enemy->getId() || claim->getSourceActor() != enemy->getId() ||
            create->getTargetActor() != viewer->getId() || claim->getTargetActor() != viewer->getId() )
          return false;
        // Check the serialized 3.3 Create body after the segment and IPC headers.
        const auto wire = create->getData();
        if( wire.size() < 32 + 0x94 || wire[ 32 + 0x90 ] != 3 || wire[ 32 + 0x7f ] != ( party ? 2 : 1 ) )
          return false;
        const auto& data = create->data();
        if( data.ContentId != ( 0x10000u | quest.getId() ) || data.OwnerId != pPlayer->getId() ||
            data.ParentId != 0 || data.MainTarget != pPlayer->getId() || data.TriggerId != trigger ||
            data.FirstAttackType != ( party ? 2 : 1 ) || data.FirstAttackId != ( party ? party : pPlayer->getId() ) ||
            claim->data().Type != data.FirstAttackType || claim->data().Id != data.FirstAttackId )
          return false;
      }
      return true;
    };

    auto ambush = [ & ]( uint16_t id, uint32_t giver, uint32_t object, uint32_t layout, uint8_t nextSeq, uint16_t scene = 100 ) {
      quest = World::Quest( id, 0, 0 );
      if( !interact( giver, 0 ) || quest.getSeq() || !interact( giver, 0, 1 ) || quest.getSeq() != 1 )
        return false;

      const uint32_t eventId = 0x10000 | id;
      events.eventStart( *pPlayer, object, eventId, Event::EventHandler::Talk, 0, 0 );
      if( !scripts.onTalk( *pPlayer, object, eventId ) || !pPlayer->getCurrentAction() )
        return false;
      pPlayer->getCurrentAction()->execute();
      pPlayer->setCurrentAction( nullptr );
      events.handleReturnEventScene( *pPlayer, eventId, scene, Common::EVENT_SCENE_ERROR_USER_CANCEL, 0, {} );
      if( quest.getSeq() != 1 || pNorth->getActiveBNpcByLayoutIdAndTriggerOwner( layout, pPlayer->getId() ) ||
          !interact( object, scene ) )
        return false;

      auto pEnemy = pNorth->getActiveBNpcByLayoutIdAndTriggerOwner( layout, pPlayer->getId() );
      if( !pEnemy || !pEnemy->isAlive() || !pEnemy->hateListHasActor( pPlayer ) ||
          !claimedOnSpawn( layout, object ) || interact( object, scene ) )
        return false;

      pEnemy->setTriggerOwnerId( pPlayer->getId() + 1 );
      scripts.onBNpcKill( { *pPlayer, *pEnemy } );
      if( quest.getSeq() != 1 )
        return false;
      pEnemy->setTriggerOwnerId( pPlayer->getId() );
      scripts.onBNpcKill( { *pPlayer, *pEnemy } );
      pEnemy->hateListClear();
      pNorth->removeActor( pEnemy );
      return quest.getSeq() == nextSeq && !pPlayer->getEventCount();
    };

    if( !ambush( 97, 1146901, 1450085, 1450088, 255 ) || !interact( 1146901, 2 ) || quest.getSeq() != 255 )
      return false;
    if( !ambush( 171, 1146890, 2509221, 2653890, 2 ) || quest.getUI8BH() || interact( 1146873, 3 ) ||
        !interact( 2621358, 98 ) || quest.getSeq() != 255 || quest.getUI8BH() != 1 || interact( 2621358, 98 ) ||
        !interact( 1146873, 3 ) || !pPlayer->getEvent( 65707 ) )
      return false;
    events.handleReturnEventScene( *pPlayer, 65707, 95, 0, 0, {} );
    if( !interact( 1146873, 3, 1 ) || !pPlayer->getEvent( 65707 ) )
      return false;
    events.handleReturnEventScene( *pPlayer, 65707, 96, 0, 1, { 0 } );
    if( pPlayer->getEventCount() || quest.getSeq() != 255 || quest.getUI8BH() != 1 )
      return false;
    if( !ambush( 99, 1481412, 1450086, 2313265, 2, 2 ) || quest.getUI8BH() != 1 ||
        !interact( 1481412, 4, 1 ) || !pPlayer->getEvent( 65635 ) )
      return false;
    events.handleReturnEventScene( *pPlayer, 65635, 5, 0, 0, {} );
    if( quest.getSeq() != 255 || quest.getUI8BH() || !interact( 1140490, 7 ) )
      return false;
    Logger::info( "Bodwine and Eadbert ambushes, owner credit and Guithrit hand-in passed" );

    auto failed = []( int line ) {
      Logger::error( "Shroud objective failed at line {}", line );
      return false;
    };
    auto start = [ & ]( uint32_t id, uint32_t giver ) {
      quest = World::Quest( static_cast< uint16_t >( id ), 0, 0 );
      if( !interact( giver, 0, 1 ) || !pPlayer->getEvent( id ) )
        return false;
      events.handleReturnEventScene( *pPlayer, id, 1, 0, 0, {} );
      return quest.getSeq() && !pPlayer->getEventCount();
    };
    auto trade = [ & ]( uint32_t actor, uint16_t scene ) {
      const auto id = 0x10000 | quest.getId();
      if( !interact( actor, scene, 1 ) || !pPlayer->getEvent( id ) )
        return false;
      events.handleReturnEventScene( *pPlayer, id, scene + 1, 0, 1, { 0 } );
      return !pPlayer->getEventCount();
    };
    auto& objects = Common::Service< InstanceObjectCache >::ref();
    auto objectId = [ & ]( uint32_t base ) {
      auto pObject = objects.getEObjByBaseId( pPlayer->getTerritoryTypeId(), base );
      return pObject ? pObject->header.InstanceID : 0u;
    };
    auto useItem = [ & ]( uint32_t item, uint32_t target, uint16_t scene, uint8_t error = 0 ) {
      const uint32_t id = 0x10000 | quest.getId();
      events.eventStart( *pPlayer, target, id, Event::EventHandler::ActionResult, 0, 0 );
      scripts.onEventItem( *pPlayer, item, id, target );
      auto pEvent = pPlayer->getEvent( id );
      const bool played = pEvent && pEvent->hasPlayedScene();
      if( played )
        events.handleReturnEventScene( *pPlayer, id, scene, error, 0, {} );
      else
        events.checkEvent( *pPlayer, id );
      return played;
    };
    auto placeItem = [ & ]( uint32_t item, Common::Vector3 pos, uint32_t layout = 0, uint16_t scene = 0,
                            uint8_t error = 0 ) {
      auto row = Common::Service< Data::ExdData >::ref().getRow< Excel::EventItem >( item );
      if( !row || pPlayer->getEventCount() || pPlayer->getCurrentAction() )
        return false;
      const uint32_t id = 0x10000 | quest.getId();
      auto& actions = Common::Service< Manager::ActionMgr >::ref();
      actions.handlePlacedEventItemAction( *pPlayer, item, row, 1, pos );
      if( auto action = pPlayer->getCurrentAction() )
      {
        action->execute();
        pPlayer->setCurrentAction( nullptr );
      }
      auto event = pPlayer->getEvent( id );
      if( layout )
      {
        if( !event || !event->hasPlayedScene() || event->getActorId() != ( ( 1ULL << 32 ) | layout ) )
          return false;
        events.handleReturnEventScene( *pPlayer, id, scene, error, 0, {} );
      }
      return !pPlayer->getEventCount() && !pPlayer->isOccupiedByEvent() &&
             !pPlayer->hasCondition( Common::PlayerCondition::Casting );
    };
    auto defeat = [ & ]( Sapphire::Territory& territory, uint32_t layout ) {
      auto pEnemy = territory.getActiveBNpcByLayoutIdAndTriggerOwner( layout, pPlayer->getId() );
      if( !pEnemy || !pEnemy->isAlive() )
        return false;
      scripts.onBNpcKill( { *pPlayer, *pEnemy } );
      pEnemy->hateListClear();
      territory.removeActor( pEnemy );
      return true;
    };

    // Black Squawk Down and Taint Misbehaving share North Shroud but have independent ambushes.
    pNorth->pushActor( pPlayer );
    quest = World::Quest( 67217 - 65536, 1, 0 );
    scripts.onWithinRange( *pPlayer, 67217, 5854746, 0, 0, 0 );
    if( !claimedOnSpawn( 5854741, 5854746 ) || !claimedOnSpawn( 5854742, 5854746 ) || !claimedOnSpawn( 5854743, 5854746 ) )
      return failed( __LINE__ );
    auto soloEnemy = pNorth->getActiveBNpcByLayoutIdAndTriggerOwner( 5854741, pPlayer->getId() );
    soloEnemy->onActionHostile( pPlayer, 2 );
    if( !claimedOnSpawn( 5854741, 5854746 ) )
      return failed( __LINE__ );
    if( !defeat( *pNorth, 5854741 ) || !defeat( *pNorth, 5854743 ) || quest.getSeq() != 1 ||
        !defeat( *pNorth, 5854742 ) || quest.getSeq() != 2 || !interact( 5854737, 14 ) ||
        quest.getSeq() != 255 || !interact( 4323301, 16 ) )
      return failed( __LINE__ );
    pPlayer->setPartyId( 0x005000000000b821ULL );
    quest = World::Quest( 67255 - 65536, 3, 0 );
    scripts.onWithinRange( *pPlayer, 67255, 5889880, 0, 0, 0 );
    if( !claimedOnSpawn( 5889882, 5889880 ) || !claimedOnSpawn( 5889881, 5889880 ) )
      return failed( __LINE__ );
    // Neither a change in combat ownership nor disbanding the party loses the quest claim.
    auto ambusher = pNorth->getActiveBNpcByLayoutIdAndTriggerOwner( 5889882, pPlayer->getId() );
    ambusher->setOwner( nullptr );
    if( !claimedOnSpawn( 5889882, 5889880 ) )
      return failed( __LINE__ );
    pPlayer->setPartyId( 0 );
    if( !claimedOnSpawn( 5889882, 5889880 ) )
      return failed( __LINE__ );
    pPlayer->setPartyId( 42 );
    if( !defeat( *pNorth, 5889882 ) || quest.getSeq() != 3 || !defeat( *pNorth, 5889881 ) ||
        quest.getSeq() != 4 || !interact( 5889858, 25 ) || quest.getSeq() != 4 ||
        !trade( 5889858, 25 ) || quest.getSeq() != 5 )
      return failed( __LINE__ );
    pPlayer->setPartyId( 0 );
    pNorth->removeActor( pPlayer );
    Logger::info( "Black mage rescue, white mage delivery and solo and party ambush claims passed" );

    quest = World::Quest( 173, 0, 0 );
    if( !interact( 1146893, 0, 1 ) || interact( 1146893, 4 ) || interact( 1332314, 3 ) ||
        !interact( 2331883, 1 ) || !interact( 2643618, 100 ) || quest.getUI8BH() != 1 ||
        !interact( 1332314, 3, 1 ) || quest.getUI8BH() || quest.getSeq() != 255 )
      return failed( __LINE__ );
    events.handleReturnEventScene( *pPlayer, 65709, 98, 0, 0, {} );
    if( !interact( 1146893, 4 ) || !start( 65710, 1146873 ) )
      return failed( __LINE__ );
    kill( 743, 192, 18 );
    kill( 744, 193, 2 );
    kill( 745, 194, 2 );
    if( quest.getUI8AL() != 2 || !interact( 1146873, 2 ) )
      return failed( __LINE__ );

    quest = World::Quest( 199, 0, 0 );
    if( !interact( 2552654, 0, 1 ) || !interact( objectId( 2000143 ), 100 ) ||
        interact( objectId( 2000143 ), 100 ) || quest.getUI8AL() != 1 ||
        !interact( objectId( 2000144 ), 98 ) || !interact( 1146888, 3 ) )
      return failed( __LINE__ );

    if( !start( 66324, 4256958 ) || !interact( objectId( 2001989 ), 3 ) || quest.getUI8BH() != 1 ||
        !trade( 3656570, 4 ) || !start( 66325, 3656534 ) || !trade( 4257008, 2 ) ||
        !start( 66331, 3656564 ) || !interact( objectId( 2001995 ), 3 ) || !trade( 3656564, 4 ) ||
        !start( 66443, 4256996 ) || !interact( 4257001, 2 ) || !start( 66445, 4257001 ) || !trade( 4262375, 2 ) )
      return failed( __LINE__ );

    if( !start( 66330, 3656564 ) || !trade( 4256840, 2 ) || quest.getSeq() != 255 || !interact( 3656564, 5 ) ||
        !start( 66332, 3656570 ) || quest.getUI8CH() != 3 || !trade( 4256844, 6 ) || interact( 4256844, 6 ) ||
        !trade( 4256842, 2 ) || !trade( 4256843, 4 ) || quest.getUI8CH() || !interact( 3656570, 8 ) )
      return failed( __LINE__ );
    Logger::info( "Fallgourd Float collection, trade and individual delivery checks passed" );

    if( !start( 66326, 4257013 ) )
      return failed( __LINE__ );
    const uint32_t hares[] = { 4286256, 4286261, 4286265 };
    for( uint8_t i = 0; i < 3; ++i )
    {
      if( !useItem( 2000620, objectId( 2001990 + i ), 3 + 2 * i ) || !defeat( *pNorth, hares[ i ] ) ||
          !quest.getBitFlag8( i + 1 ) || quest.getUI8AH() != i + 1 )
        return failed( __LINE__ );
    }
    if( !interact( 4257013, 8 ) || !start( 66328, 3656570 ) ||
        !useItem( 2000623, objectId( 2001993 ), 3 ) || useItem( 2000623, objectId( 2001993 ), 3 ) ||
        !useItem( 2000623, objectId( 2001994 ), 5 ) || !interact( 3656570, 6 ) ||
        !start( 66334, 4256844 ) || !useItem( 2000629, objectId( 2001996 ), 3 ) ||
        !useItem( 2000629, objectId( 2001997 ), 5 ) || !useItem( 2000629, objectId( 2001998 ), 7 ) ||
        !interact( 4256844, 8 ) )
      return failed( __LINE__ );

    if( !start( 66329, 3656570 ) )
      return failed( __LINE__ );
    events.eventStart( *pPlayer, 4286922, 66329, Event::EventHandler::Talk, 0, 0 );
    scripts.onWithinRange( *pPlayer, 66329, 4286922, 0, 0, 0 );
    events.handleReturnEventScene( *pPlayer, 66329, 2, 0, 0, {} );
    if( !defeat( *pNorth, 4286954 ) || !interact( 4256836, 6 ) || !interact( 3656570, 8 ) ||
        !start( 66421, 4257011 ) || !useItem( 2000690, objectId( 2002106 ), 3 ) ||
        !defeat( *pNorth, 4289819 ) || !defeat( *pNorth, 4289816 ) || !interact( 4257011, 4 ) ||
        !start( 66442, 4256995 ) || !interact( objectId( 2002133 ), 3 ) ||
        !defeat( *pNorth, 4293068 ) || !defeat( *pNorth, 4293071 ) || !interact( 4256995, 6 ) ||
        !start( 66444, 4257001 ) || !useItem( 2000709, objectId( 2002134 ), 3 ) ||
        !defeat( *pNorth, 4293085 ) || !defeat( *pNorth, 4293087 ) || !defeat( *pNorth, 4293088 ) ||
        !interact( 4257001, 4 ) )
      return failed( __LINE__ );
    Logger::info( "North Shroud event items, ambushes, rescue and blockade passed" );

    auto captureIn = [ & ]( Sapphire::Territory& territory, uint32_t layout, uint32_t item, uint8_t threshold = 50 ) {
      auto pEnemy = territory.createBNpcFromLayoutId( layout, 0, Common::BNpcType::Enemy );
      if( !pEnemy )
        return false;
      pEnemy->hateListAdd( pPlayer, 1 );
      const auto limit = pEnemy->getMaxHp() * threshold / 100;
      pEnemy->setHp( limit + 1 );
      useItem( item, pEnemy->getId(), 0 );
      if( !pEnemy->isAlive() )
        return false;
      pEnemy->setHp( limit );
      useItem( item, pEnemy->getId(), 0 );
      return !pEnemy->isAlive();
    };
    if( !start( 66327, 4257013 ) || !captureIn( *pNorth, 1144155, 2000621 ) || !trade( 4256976, 2 ) ||
        !start( 66333, 4256844 ) || !captureIn( *pNorth, 1369197, 2000627 ) || !captureIn( *pNorth, 1369203, 2000627 ) ||
        quest.getUI8BL() != 2 || !trade( 4256844, 2 ) )
      return failed( __LINE__ );

    pPlayer->setTerritoryId( zone.getGuId() );
    pPlayer->setTerritoryTypeId( zone.getTerritoryTypeId() );
    quest = World::Quest( 378, 0, 0 );
    if( !interact( 1317430, 0, 1 ) || !interact( objectId( 2001084 ), 98 ) || !defeat( zone, 3856501 ) ||
        interact( objectId( 2001084 ), 98 ) || !interact( objectId( 2001083 ), 100 ) ||
        !defeat( zone, 3812252 ) || !interact( 1317430, 3 ) )
      return failed( __LINE__ );
    Logger::info( "Shroud search sites, bounded hunt counters and Look, but Won't Touch passed" );

    quest = World::Quest( 47, 0, 0 );
    if( !interact( 1141274, 0, 1 ) || quest.getUI8CL() != 1 ||
        !useItem( 2000230, objectId( 2000908 ), 100 ) || !defeat( zone, 3776272 ) ||
        quest.getUI8AH() || !defeat( zone, 3776273 ) || quest.getUI8AH() != 1 ||
        !useItem( 2000230, objectId( 2000911 ), 94 ) || !defeat( zone, 3776279 ) ||
        !defeat( zone, 3776278 ) || quest.getSeq() != 2 || !interact( 1141274, 5 ) ||
        !interact( objectId( 2000914 ), 92 ) || !defeat( zone, 3777647 ) ||
        !interact( objectId( 2000915 ), 90 ) || !defeat( zone, 3777652 ) ||
        !interact( objectId( 2000916 ), 88 ) || !defeat( zone, 3777654 ) || quest.getSeq() != 4 )
      return failed( __LINE__ );

    auto guild = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByTypeId( 133 );
    auto returnPoint = objects.getPopRangeInfo( 3927442 );
    if( !guild || !returnPoint || returnPoint->m_territoryTypeId != 133 )
      return failed( __LINE__ );
    const auto wasLoaded = pPlayer->isLoadingComplete();
    pPlayer->setTerritoryId( guild->getGuId() );
    pPlayer->setTerritoryTypeId( guild->getTerritoryTypeId() );
    pPlayer->setLoadingComplete( true );
    if( !interact( 1141271, 9, 0, Common::EVENT_SCENE_ERROR_TARGET_CHANGED ) || quest.getSeq() != 4 ||
        pPlayer->isOccupiedByEvent() || !interact( 1141271, 9 ) || quest.getSeq() != 255 || pPlayer->getEventCount() )
      return failed( __LINE__ );

    // Run the pending return before acknowledging it.
    pPlayer->setConnected( true );
    auto& returnTasks = Common::Service< Manager::TaskMgr >::ref();
    returnTasks.update( Common::Util::getTimeMs() );
    returnTasks.update( Common::Util::getTimeMs() + 1100 );
    pPlayer->setCondition( Common::PlayerCondition::BetweenAreas );
    if( !Common::Service< Manager::WarpMgr >::ref().finishWarp( *pPlayer ) ||
        Common::Util::distance( pPlayer->getPos(), returnPoint->m_pos ) > 0.1f )
      return failed( __LINE__ );
    if( pPlayer->hasCondition( Common::PlayerCondition::BetweenAreas ) || pPlayer->isOccupiedByEvent() ||
        !interact( 1141274, 10 ) || quest.getSeq() != 255 || pPlayer->getEventCount() )
      return failed( __LINE__ );
    pPlayer->setLoadingComplete( wasLoaded );
    pPlayer->setTerritoryId( zone.getGuId() );
    pPlayer->setTerritoryTypeId( zone.getTerritoryTypeId() );
    Logger::info( "Weakened captures and Spear of the Fearless passed" );


    // Exercise the real event callbacks and leave each reward window unclaimed.
    auto finishTalk = [ & ]( uint32_t actor, uint16_t scene ) {
      return quest.getSeq() == 255 && interact( actor, scene ) && !pPlayer->getEventCount();
    };
    Network::GameConnection sayConnection( std::make_shared< Network::Hive >(), nullptr );
    auto sayAt = [ & ]( uint32_t id, uint32_t actor, uint32_t phrase, uint16_t scene ) {
      auto layout = exd.getRow< Excel::Level >( actor );
      if( !layout )
        return false;
      const auto& location = layout->data();
      pPlayer->setTerritoryTypeId( location.TerritoryType );
      pPlayer->setPos( { location.TransX, location.TransY, location.TransZ }, false );
      Network::Packets::FFXIVARR_PACKET_RAW packet{};
      const uint32_t args[] = { actor, 1, id, phrase };
      const auto header = sizeof( Network::Packets::FFXIVARR_IPC_HEADER );
      packet.data.resize( header + sizeof( args ) );
      packet.data[ 2 ] = 0xc9;
      packet.data[ 3 ] = 1;
      std::memcpy( packet.data.data() + header, args, sizeof( args ) );
      sayConnection.startEventSayHandler( packet, *pPlayer );
      auto event = pPlayer->getEvent( id );
      if( !event || !event->hasPlayedScene() || !event->acceptsReturn( scene ) )
        return false;
      events.handleReturnEventScene( *pPlayer, id, scene, 0, 0, {} );
      return true;
    };
    const auto savedPosition = pPlayer->getPos();
    const auto savedType = pPlayer->getTerritoryTypeId();
    pPlayer->setHp( 1 );
    // HeaVna607 checks the same spoken text for both actors, then returns
    // actor-specific say IDs 0 and 1 while the corresponding bit is clear.
    for( bool reversed : { false, true } )
    {
      const auto first = reversed ? 5917327u : 5863980u;
      const auto second = reversed ? 5863980u : 5917327u;
      const auto phrase = reversed ? 1u : 0u;
      const uint16_t scene = reversed ? 14 : 12;
      pPlayer->setTerritoryTypeId( 478 );
      if( !start( 67192, 5864082 ) || quest.getSeq() != 1 || sayAt( 67192, first, phrase, scene ) ||
          !interact( 5863813, 6 ) || quest.getSeq() != 2 || sayAt( 67192, 5863813, 0, 12 ) ||
          sayAt( 67192, first, 1 - phrase, scene ) || !sayAt( 67192, first, phrase, scene ) ||
          quest.getUI8AL() != 1 || !quest.getBitFlag8( phrase + 1 ) || quest.getBitFlag8( 2 - phrase ) ||
          sayAt( 67192, first, phrase, scene ) || !sayAt( 67192, second, 1 - phrase, reversed ? 12 : 14 ) ||
          quest.getSeq() != 255 || sayAt( 67192, first, phrase, scene ) || !finishTalk( 5864082, 20 ) )
        return failed( __LINE__ );
    }
    Logger::info( "Golems Begone offer, briefing, both speech orders, duplicate rejection and reward scene passed" );
    auto say = [ & ]( uint32_t phrase, uint16_t scene ) { return sayAt( 66964, 4633435, phrase, scene ); };
    if( !start( 66964, 1144288 ) || !interact( 4633435, 2 ) || say( 1, 6 ) || !say( 0, 4 ) ||
        !say( 1, 6 ) || !interact( 4633435, 7 ) || !say( 2, 9 ) || !trade( 4633435, 10 ) ||
        quest.getUI8BH() || !say( 3, 13 ) || !finishTalk( 1144288, 14 ) )
      return failed( __LINE__ );
    pPlayer->setTerritoryTypeId( savedType );
    pPlayer->setPos( savedPosition, false );
    quest = World::Quest( 673, 0, 0 );
    if( !interact( 4082255, 0, 1 ) || !finishTalk( 1673081, 1 ) )
      return failed( __LINE__ );

    pPlayer->setClassJob( Common::ClassJob::Conjurer );
    quest = World::Quest( 211, 0, 0 );
    if( !interact( 1170796, 0, 1 ) )
      return failed( __LINE__ );
    kill( 37, 37, 4 );
    kill( 49, 49, 3 );
    kill( 47, 47, 3 );
    if( quest.getUI8AL() != 3 || !finishTalk( 1170796, 1 ) )
      return failed( __LINE__ );

    pPlayer->setClassJob( Common::ClassJob::Lancer );
    auto enter = [ & ]( uint32_t range, uint16_t scene ) {
      const auto id = 0x10000u | quest.getId();
      events.eventStart( *pPlayer, range, id, Event::EventHandler::Talk, 0, 0 );
      scripts.onWithinRange( *pPlayer, id, range, 0, 0, 0 );
      events.handleReturnEventScene( *pPlayer, id, scene, 0, 0, {} );
    };
    for( bool starter : { true, false } )
    {
      if( !start( starter ? 65571 : 65679, ywain ) || pPlayer->isOccupiedByEvent() ||
          pPlayer->hasCondition( Common::PlayerCondition::BetweenAreas ) )
        return failed( __LINE__ );
      enter( starter ? 3785532 : 3895753, 2 );
      if( !defeat( zone, 3785539 ) || !interact( objectId( starter ? 2000966 : 2000967 ), 3 ) ||
          quest.getSeq() != 1 || !defeat( zone, 3785540 ) || !interact( objectId( starter ? 2000966 : 2000967 ), 4 ) ||
          quest.getSeq() != 2 || quest.getUI8AL() )
        return failed( __LINE__ );
      enter( starter ? 3785665 : 3895754, 7 );
      if( !defeat( zone, 3785704 ) || !defeat( zone, 3785703 ) || !interact( objectId( starter ? 2000917 : 2000918 ), 9 ) ||
          quest.getUI8BH() != 1 || !trade( ywain, 12 ) )
        return failed( __LINE__ );
    }
    Logger::info( "Gridania greetings, Call of the Sea, My First Cane and both Courage of Stone routes passed" );

    quest = World::Quest( 160, 0, 0 );
    if( !interact( 1146413, 0, 1 ) )
      return failed( __LINE__ );
    constexpr std::array< uint32_t, 6 > slugs{ 1886902, 1886903, 1887083, 1887164, 1887165, 1887166 };
    for( uint8_t i = 0; i < 3; ++i )
    {
      const auto target = objectId( 2000043 + i );
      if( !useItem( 2000100, target, 100 - i * 2 ) || !defeat( zone, slugs[ 2 * i ] ) ||
          quest.getUI8AH() != i || !defeat( zone, slugs[ 2 * i + 1 ] ) || useItem( 2000100, target, 100 - i * 2 ) )
        return failed( __LINE__ );
    }
    if( !finishTalk( 1146413, 4 ) || !start( 66340, 4257902 ) )
      return failed( __LINE__ );
    kill( 48, 166, 1 );
    if( quest.getUI8BH() )
      return failed( __LINE__ );
    kill( 48, 48, 6 );
    if( quest.getUI8BH() != 5 || !trade( 4257902, 2 ) )
      return failed( __LINE__ );

    auto markedHunt = [ & ]( Sapphire::Territory& territory, uint32_t layout, uint32_t item ) {
      auto pEnemy = territory.createBNpcFromLayoutId( layout, 0, Common::BNpcType::Enemy );
      if( !pEnemy )
        return false;
      scripts.onBNpcKill( { *pPlayer, *pEnemy } );
      if( quest.getSeq() != 1 )
        return false;
      useItem( item, pEnemy->getId(), 0 );
      kill( pEnemy->getBNpcBaseId(), pEnemy->getBNpcNameId(), 1 );
      if( quest.getSeq() != 1 )
        return false;
      scripts.onBNpcKill( { *pPlayer, *pEnemy } );
      territory.removeActor( pEnemy );
      return quest.getSeq() == 255;
    };
    if( !start( 66341, 4257902 ) || !captureIn( zone, 2154901, 2000632 ) ||
        quest.getUI8BH() != 1 || !trade( 4257902, 2 ) || !start( 66343, 4257902 ) ||
        !markedHunt( zone, 3693188, 2000958 ) || !trade( 4257902, 2 ) || !start( 66342, 4257903 ) ||
        !interact( objectId( 2002004 ), 5 ) || interact( objectId( 2002004 ), 5 ) ||
        !interact( objectId( 2002003 ), 3 ) || !interact( objectId( 2002005 ), 7 ) ||
        quest.getUI8BH() != 3 || !trade( 4257903, 8 ) )
      return failed( __LINE__ );
    Logger::info( "Central Shroud slug sites, Marcette hunts and Hopeseed Pond samples passed" );

    auto moveTo = [ & ]( Sapphire::Territory& territory ) {
      pPlayer->setTerritoryId( territory.getGuId() );
      pPlayer->setTerritoryTypeId( territory.getTerritoryTypeId() );
    };
    auto& territories = Common::Service< Manager::TerritoryMgr >::ref();
    auto springs = territories.getTerritoryByTypeId( 146 );
    if( !springs )
      return false;
    moveTo( *springs );
    if( !start( 66359, 4254008 ) )
      return failed( __LINE__ );
    scripts.onWithinRange( *pPlayer, 66359, 4293204, 0, 0, 0 );
    if( !defeat( *springs, 4293202 ) || interact( 4293201, 4 ) ||
        !defeat( *springs, 4293203 ) || !interact( 4293201, 4 ) || quest.getSeq() != 255 )
      return failed( __LINE__ );

    if( !start( 66366, 4254009 ) || !interact( 4254008, 2 ) || !interact( 4297366, 3 ) ||
        quest.getUI8BH() != 3 || !captureIn( *springs, 4132355, 2000647 ) ||
        quest.getUI8BH() != 2 || quest.getUI8BL() != 1 || !captureIn( *springs, 4132358, 2000647 ) ||
        !captureIn( *springs, 4132359, 2000647 ) || quest.getSeq() != 4 ||
        quest.getUI8BH() || quest.getUI8BL() != 3 || !trade( 4297366, 5 ) || quest.getSeq() != 255 )
      return failed( __LINE__ );
    Logger::info( "Forgotten Springs rescue, weakened angler captures and delivery passed" );

    auto pEast = territories.getTerritoryByTypeId( 152 );
    auto pSouth = territories.getTerritoryByTypeId( 153 );
    if( !pEast || !pSouth )
      return failed( __LINE__ );
    // Questions and Lancers uses a single layout for all five Blood Bats.
    const auto oldClass = pPlayer->getClass();
    pPlayer->setClassJob( Common::ClassJob::Lancer );
    pPlayer->setPartyId( 42 );
    moveTo( *pEast );
    pEast->pushActor( pPlayer );
    auto bats = [ & ] {
      std::vector< Entity::BNpcPtr > group;
      for( const auto& [ id, enemy ] : pEast->getBNpcs() )
        if( enemy->getLayoutId() == 3783324 && enemy->getTriggerOwnerId() == pPlayer->getId() && enemy->isAlive() )
          group.push_back( enemy );
      return group;
    };
    auto lure = [ & ] { return useItem( 2000243, 3783340, 3 ); };
    quest = World::Quest( 65974 - 65536, 1, 0 );
    if( !interact( 1332304, 1 ) || quest.getUI8BH() != 1 || !interact( 3783340, 2 ) ||
        !lure() || !quest.getBitFlag8( 1 ) || bats().size() != 5 || !lure() || bats().size() != 5 )
      return failed( __LINE__ );
    kill( 38, 612, 1 );
    if( quest.getUI8AL() )
      return failed( __LINE__ );
    for( unsigned i = 0; i < 5; ++i )
    {
      const auto remaining = bats();
      if( remaining.size() != 5 - i || quest.getSeq() != 2 || quest.getUI8AL() != i )
        return failed( __LINE__ );
      const auto& bat = remaining.front();
      Network::Packets::WorldPackets::Server::NpcSpawnPacket packet( *bat, *pPlayer );
      if( packet.data().FirstAttackType != 2 || packet.data().FirstAttackId != pPlayer->getPartyId() ||
          packet.data().ContentId != 65974 || packet.data().OwnerId != pPlayer->getId() ||
          packet.data().TriggerId != 3783340 ||
          !bat->hateListHasActor( pPlayer ) )
        return failed( __LINE__ );
      bat->setHp( 0 );
      scripts.onBNpcKill( { *pPlayer, *bat } );
      bat->hateListClear();
      pEast->removeActor( bat );
      if( i == 2 )
      {
        // Simulate leaving with three kills, then retry with the old save.
        Common::Service< Manager::QuestMgr >::ref().clearEnemies( pPlayer->getId(), quest.getId() );
        if( !bats().empty() || quest.getBitFlag8( 1 ) || !lure() || bats().size() != 2 )
          return failed( __LINE__ );
      }
    }
    if( quest.getSeq() != 3 || quest.getUI8BH() || quest.getBitFlag8( 1 ) || lure() ||
        !bats().empty() || !interact( 1332304, 14 ) )
      return failed( __LINE__ );
    pEast->removeActor( pPlayer );
    moveTo( *pSouth );
    // Check the packed item counts the 3.3 client uses to populate Key Items.
    if( !interact( 1146551, 15, 0, 1 ) || quest.getSeq() != 4 || quest.getUI8B() ||
        !interact( 1146551, 15 ) || quest.getSeq() != 5 || quest.getUI8B() != 0x10 ||
        !interact( 3781604, 16 ) || !useItem( 2000232, 3781604, 17, 1 ) ||
        quest.getSeq() != 5 || quest.getUI8B() != 0x10 || !interact( 3781604, 16 ) ||
        !useItem( 2000232, 3781604, 17 ) || quest.getSeq() != 6 || quest.getUI8B() ||
        useItem( 2000232, 3781604, 17 ) || !interact( 1146551, 19 ) )
      return failed( __LINE__ );
    moveTo( *pNorth );
    pNorth->pushActor( pPlayer );
    if( !interact( 3656581, 20 ) )
      return failed( __LINE__ );
    kill( 17, 17, 3 );
    if( quest.getSeq() != 8 || quest.getUI8B() != 3 || quest.getUI8C() )
      return failed( __LINE__ );
    kill( 17, 17, 3 );
    if( quest.getSeq() != 9 || quest.getUI8B() != 6 || quest.getUI8C() || !interact( 3781816, 25 ) ||
        pNorth->getActiveBNpcByLayoutIdAndTriggerOwner( 3781827, pPlayer->getId() ) ||
        !trade( 3781816, 25 ) || !claimedOnSpawn( 3781827, 3781816 ) || !defeat( *pNorth, 3781827 ) ||
        quest.getUI8B() || !interact( 3656581, 29 ) || !finishTalk( 1141274, 33 ) )
      return failed( __LINE__ );
    pNorth->removeActor( pPlayer );
    pPlayer->setPartyId( 0 );
    pPlayer->setClassJob( oldClass );
    Logger::info( "Questions and Lancers bat group, private claims, partial retry, mead cancellation and balloon finger counts passed" );

    moveTo( *pEast );
    // First Contact. Exercise the wire handler with emote_quest's nonzero
    // padding, then retry Komuxio from a saved post-dance journal slot.
    {
      constexpr uint32_t firstContact = 66251;
      constexpr uint32_t komuxio = 1146516;
      auto pending = [ & ]( uint16_t scene ) {
        const auto event = pPlayer->getEvent( firstContact );
        return event && event->acceptsReturn( scene );
      };
      auto emote = [ & ]( uint8_t id ) {
        Network::Packets::FFXIVARR_PACKET_RAW packet{};
        const uint32_t args[] = { komuxio, 1, firstContact, 0xFA863B00u | id };
        const auto header = sizeof( Network::Packets::FFXIVARR_IPC_HEADER );
        packet.data.resize( header + sizeof( args ) );
        packet.data[ 2 ] = 0xc3;
        packet.data[ 3 ] = 1;
        std::memcpy( packet.data.data() + header, args, sizeof( args ) );
        sayConnection.eventHandlerEmote( packet, *pPlayer );
      };
      quest = World::Quest( firstContact - 65536, 0, 0 );
      if( !interact( 2339530, 0, 1 ) || !pending( 90 ) )
        return failed( __LINE__ );
      events.handleReturnEventScene( *pPlayer, firstContact, 90, 0, 0, {} );
      if( quest.getSeq() != 1 || quest.getUI8B() != 0x10 || !interact( 4249560, 2 ) ||
          quest.getUI8B() != 0x11 || !interact( komuxio, 3 ) || !interact( komuxio, 4 ) || quest.getSeq() != 3 )
        return failed( __LINE__ );
      emote( 5 );
      if( !pending( 6 ) )
        return failed( __LINE__ );
      events.handleReturnEventScene( *pPlayer, firstContact, 6, 0, 0, {} );
      emote( 11 );
      if( !pending( 5 ) || pPlayer->getEvent( firstContact )->getEventParam() != 11 )
        return failed( __LINE__ );
      events.handleReturnEventScene( *pPlayer, firstContact, 5, 1, 0, {} );
      if( quest.getSeq() != 3 || pPlayer->getEventCount() )
        return failed( __LINE__ );
      emote( 11 );
      events.handleReturnEventScene( *pPlayer, firstContact, 5, 0, 0, {} );
      if( quest.getSeq() != 255 || quest.getUI8B() != 0x11 || pPlayer->getEventCount() ||
          pPlayer->isOccupiedByEvent() || !interact( komuxio, 7 ) || pPlayer->getEventCount() )
        return failed( __LINE__ );
      quest = World::Quest( firstContact - 65536, 255, 0 );
      quest.setUI8B( 0x11 );
      emote( 11 );
      if( pPlayer->getEventCount() || !interact( komuxio, 7, 1 ) || !pending( 8 ) )
        return failed( __LINE__ );
      events.handleReturnEventScene( *pPlayer, firstContact, 8, 0, 0, {} );
      if( !pending( 9 ) )
        return failed( __LINE__ );
      events.handleReturnEventScene( *pPlayer, firstContact, 9, 0, 2, { 0, 0 } );
      if( pPlayer->getEventCount() || quest.getSeq() != 255 || quest.getUI8B() != 0x11 ||
          !interact( komuxio, 7 ) || pPlayer->getEventCount() )
        return failed( __LINE__ );
      Logger::info( "First Contact padded dance, Komuxio trade, reward cancellation and retry passed" );
    }

    // Little Solace through the Waking Sands. Test both sides of each solo
    // battle here. The battle suite checks the victory transitions themselves.
    {
      constexpr uint32_t ko = 1146516, buscarron = 1146551, teteroon = 4250526;
      auto emoteAt = [&]( uint32_t target, uint8_t emote, uint16_t scene ) {
        const auto id = 0x10000 | quest.getId();
        events.eventStart( *pPlayer, target, id, Event::EventHandler::Emote, 0, emote );
        scripts.onEmote( *pPlayer, target, id, emote );
        const auto event = pPlayer->getEvent( id );
        if( !event || !event->acceptsReturn( scene ) )
        {
          events.checkEvent( *pPlayer, id );
          return false;
        }
        events.handleReturnEventScene( *pPlayer, id, scene, 0, 0, {} );
        return !pPlayer->getEventCount();
      };
      auto offerWithMovie = [&]( uint32_t id, uint32_t actor ) {
        quest = World::Quest( static_cast< uint16_t >( id ), 0, 0 );
        if( !interact( actor, 0, 1 ) || !pPlayer->getEvent( id ) || !pPlayer->getEvent( id )->acceptsReturn( 90 ) )
          return false;
        events.handleReturnEventScene( *pPlayer, id, 90, 0, 0, {} );
        return quest.getSeq() == 1 && !pPlayer->getEventCount();
      };
      auto enter = [&]( uint16_t territory, uint16_t scene ) {
        const auto id = 0x10000 | quest.getId();
        pPlayer->setTerritoryTypeId( territory );
        events.eventStart( *pPlayer, pPlayer->getId(), id, Event::EventHandler::EnterTerritory, 0, territory );
        scripts.onEnterTerritory( *pPlayer, id, 0, 0 );
        const auto event = pPlayer->getEvent( id );
        if( !event || !event->acceptsReturn( scene ) )
        {
          events.checkEvent( *pPlayer, id );
          return false;
        }
        events.handleReturnEventScene( *pPlayer, id, scene, 0, 0, {} );
        return !pPlayer->getEventCount();
      };

      quest = World::Quest( 66253 - 65536, 0, 0 );
      constexpr uint32_t sylphs[] = { 1332293, 3638263, 1146512, 1146521, 1146520, 1146523, 1146514, 2360718 };
      if( !interact( 4250366, 0, 1 ) || !emoteAt( sylphs[ 0 ], 5, 3 ) || quest.getUI8AH() )
        return failed( __LINE__ );
      for( int i = 7; i >= 0; --i )
      {
        if( !emoteAt( sylphs[ i ], 11, 2 + i * 3 ) || emoteAt( sylphs[ i ], 11, 2 + i * 3 ) )
          return failed( __LINE__ );
      }
      if( !finishTalk( 4250366, 25 ) )
        return failed( __LINE__ );

      quest = World::Quest( 66254 - 65536, 0, 0 );
      if( !interact( 4250368, 0, 1 ) || !interact( 1146520, 1 ) || !interact( 4268626, 2, 0, 1 ) || quest.getUI8AL() )
        return failed( __LINE__ );
      kill( 7, 7, 5 );
      kill( 179, 223, 5 );
      for( uint8_t i = 0; i < 5; ++i )
        if( !interact( 4268626 + i, 2 + i ) || interact( 4268626 + i, 2 + i ) )
          return failed( __LINE__ );
      if( quest.getSeq() != 2 || quest.getUI8CH() != 5 || quest.getUI8BL() )
        return failed( __LINE__ );
      kill( 7, 2157, 5 );
      if( quest.getSeq() != 255 || quest.getUI8BH() != 5 || !trade( ko, 12 ) || !start( 66255, ko ) ||
          !interact( 1146521, 2 ) || !interact( 2360718, 3 ) || !interact( 1146486, 4 ) ||
          !interact( 2339532, 5 ) || !interact( ko, 6 ) )
        return failed( __LINE__ );
      scripts.onWithinRange( *pPlayer, 66255, 4289786, 0, 0, 0 );
      for( auto layout : { 4278167, 4278153, 4278162, 4278151 } )
        if( !interact( 4268643, 8 ) || quest.getSeq() != 3 || !defeat( *pEast, layout ) )
          return failed( __LINE__ );
      if( !interact( 4268643, 9 ) || quest.getUI8BH() != 1 || !trade( ko, 12 ) )
        return failed( __LINE__ );

      if( !start( 66256, 4249638 ) || !emoteAt( 4249638, 28, 3 ) || !emoteAt( 4249638, 44, 6 ) ||
          !emoteAt( 4249638, 29, 9 ) || !start( 66257, 4249638 ) || !interact( 3721321, 3 ) )
        return failed( __LINE__ );
      for( auto layout : { 3721323, 3862554, 3862557, 3862558 } )
        if( !defeat( *pEast, layout ) )
          return failed( __LINE__ );
      if( !finishTalk( 4249638, 7 ) || !start( 66258, 1332293 ) || !interact( 4268671, 5 ) ||
          !defeat( *pEast, 4278251 ) || !interact( 4268670, 3 ) || !defeat( *pEast, 4278237 ) ||
          quest.getSeq() != 1 || quest.getUI8AL() != 1 || !defeat( *pEast, 4278233 ) || !finishTalk( 1332293, 6 ) ||
          !start( 66259, 1332293 ) || !interact( 4268683, 3 ) || !interact( 4268684, 5 ) ||
          !interact( 4268685, 7 ) || quest.getUI8BH() != 3 || !trade( 1332293, 8 ) )
        return failed( __LINE__ );

      if( !offerWithMovie( 66260, ko ) || !interact( 3775547, 2 ) || !interact( ko, 3 ) ||
          !interact( 3853930, 4 ) || quest.getSeq() != 3 )
        return failed( __LINE__ );
      quest.setSeq( 255 );
      if( !finishTalk( ko, 11 ) || !start( 66261, ko ) || !interact( 1141151, 2 ) || !interact( 1317444, 3 ) )
        return failed( __LINE__ );
      moveTo( *pSouth );
      if( !finishTalk( buscarron, 4 ) || !start( 66262, buscarron ) || !interact( 4268735, 2 ) ||
          !interact( 4268738, 4 ) || !useItem( 2000580, 4268738, 5 ) || !interact( 4268740, 6 ) ||
          !interact( 4268741, 7 ) || !interact( 3767183, 10 ) || !useItem( 2000581, 3767183, 11 ) ||
          !finishTalk( buscarron, 13 ) )
        return failed( __LINE__ );

      if( !start( 66268, 1146560 ) )
        return failed( __LINE__ );
      const Common::Vector3 cases[] = { { -287.321f, 24.9025f, -194.148f }, { -294.333f, 24.2689f, -207.631f },
                                        { -294.176f, 25.022f, -194.072f } };
      for( uint8_t i = 0; i < 3; ++i )
      {
        const auto layout = objectId( 2001942 + i );
        if( !layout || !interact( layout, 2 + 2 * i ) ||
            !placeItem( 2000586, cases[ i ], layout, 3 + 2 * i ) ||
            !placeItem( 2000586, cases[ i ] ) || quest.getUI8CH() != 2 - i )
          return failed( __LINE__ );
      }
      if( !finishTalk( 1146560, 8 ) || !start( 66269, buscarron ) || !interact( 4069594, 2 ) ||
          !trade( 2073887, 3 ) || quest.getSeq() != 2 )
        return failed( __LINE__ );
      // The inventory-backed success case runs in testRegionalTurnIns.
      quest.setSeq( 3 );
      if( !interact( 4489524, 5 ) ||
          !interact( 4147201, 6 ) || quest.getUI8BH() != 1 || !trade( teteroon, 8 ) )
        return failed( __LINE__ );
      quest = World::Quest( 66270 - 65536, 0, 0 );
      if( !interact( teteroon, 0, 1 ) || !useItem( 2000588, 4268842, 2 ) )
        return failed( __LINE__ );
      kill( 28, 28, 5 );
      if( quest.getSeq() != 255 || quest.getUI8BL() != 1 || quest.getUI8CH() != 5 || !trade( teteroon, 3 ) ||
          !start( 66273, teteroon ) || !trade( buscarron, 2 ) || !start( 66274, buscarron ) )
        return failed( __LINE__ );
      for( uint8_t i = 0; i < 5; ++i )
        if( !interact( objectId( 2001949 + i ), 3 + 2 * i ) )
          return failed( __LINE__ );
      if( !defeat( *pSouth, 4278551 ) || !defeat( *pSouth, 4278548 ) || quest.getSeq() != 1 ||
          !defeat( *pSouth, 4278555 ) || !finishTalk( buscarron, 12 ) || !offerWithMovie( 66276, buscarron ) ||
          !interact( 4250806, 2 ) || !interact( 4250809, 3 ) || !interact( 4250811, 12 ) ||
          !defeat( *pSouth, 4293402 ) || !interact( 4250811, 23 ) || !interact( 4250812, 26 ) ||
          !interact( 4250774, 29 ) || quest.getSeq() != 6 )
        return failed( __LINE__ );
      quest.setSeq( 255 );
      if( !finishTalk( buscarron, 32 ) || !start( 66050, buscarron ) || !interact( 1506869, 2 ) ||
          !interact( 1506869, 3 ) || enter( 153, 4 ) || quest.getSeq() != 2 )
        return failed( __LINE__ );
      quest.setSeq( 3 );
      if( enter( 152, 4 ) || !enter( 153, 4 ) || !finishTalk( buscarron, 5 ) ||
          !start( 66279, buscarron ) || !trade( 1146512, 2 ) )
        return failed( __LINE__ );

      moveTo( *pEast );
      auto marker = exd.getRow< Excel::Level >( 4323294 );
      if( !marker || !start( 66280, ko ) )
        return failed( __LINE__ );
      const auto pos = pPlayer->getPos();
      const auto& location = marker->data();
      pPlayer->setPos( { location.TransX, location.TransY, location.TransZ }, false );
      if( !emoteAt( 0, 22, 3 ) || quest.getUI8BH() != 1 || !trade( 1141151, 7 ) ||
          !start( 66282, 1141151 ) || !interact( 3985698, 2 ) || !enter( 212, 3 ) || !finishTalk( 4259223, 4 ) )
        return failed( __LINE__ );
      moveTo( *pEast );
      pPlayer->setPos( pos, false );
      Logger::info( "Sylph and Buscarron objectives, trades, ambushes and Toto-Rak return passed" );

      auto npc = [&]( uint32_t base ) -> uint32_t {
        for( uint16_t type = 128; type <= 160; ++type )
          if( auto entries = objects.getAllENpc( type ) )
            for( const auto& [ layout, entry ] : *entries )
              if( entry && entry->header.BaseId == base )
                return layout;
        return 0;
      };
      auto highbridge = territories.getTerritoryByTypeId( 145 );
      auto lower = territories.getTerritoryByTypeId( 135 );
      auto coast = territories.getTerritoryByTypeId( 137 );
      if( !highbridge || !lower || !coast )
        return failed( __LINE__ );
      moveTo( *highbridge );
      if( !start( 66284, npc( 1006196 ) ) || !interact( npc( 1006205 ), 4 ) ||
          interact( npc( 1006205 ), 4 ) || quest.getUI8AH() != 1 || quest.getUI8BH() != 1 ||
          !interact( npc( 1006204 ), 2 ) || !interact( npc( 1006206 ), 6 ) || !finishTalk( npc( 1006196 ), 8 ) ||
          !start( 66292, npc( 1006196 ) ) || !useItem( 2000604, objectId( 2001965 ), 3 ) ||
          !defeat( *highbridge, 4279981 ) || quest.getUI8BH() != 1 || !trade( npc( 1006196 ), 4 ) )
        return failed( __LINE__ );
      moveTo( *springs );
      if( !start( 66314, npc( 1006226 ) ) || !interact( npc( 1006228 ), 2 ) ||
          !defeat( *springs, 4279874 ) || quest.getSeq() != 1 || !interact( npc( 1006228 ), 2 ) ||
          springs->getActiveBNpcByLayoutIdAndTriggerOwner( 4279874, pPlayer->getId() ) ||
          !defeat( *springs, 4279871 ) || !interact( npc( 1006228 ), 3 ) || !finishTalk( npc( 1006215 ), 4 ) )
        return failed( __LINE__ );
      if( !offerWithMovie( 66318, npc( 1006215 ) ) || !interact( objectId( 2001981 ), 7 ) ||
          !interact( npc( 1007616 ), 3 ) || !interact( npc( 1007617 ), 4 ) || !interact( objectId( 2001980 ), 5 ) ||
          quest.getUI8D() != 0x11 || !interact( npc( 1006225 ), 2 ) || quest.getUI8B() != 0x11 ||
          !trade( npc( 1006215 ), 10 ) || !interact( npc( 1006230 ), 13 ) || quest.getSeq() != 3 )
        return failed( __LINE__ );
      moveTo( *pNorth );
      const Common::Vector3 hit{ -222.87529f, -66.36122f, 397.27835f };
      if( !start( 66323, npc( 1006241 ) ) || !interact( objectId( 2001983 ), 2 ) ||
          !placeItem( 2000616, { -232.f, -66.f, 397.f } ) || quest.getSeq() != 1 ||
          !placeItem( 2000616, hit, 4273290, 3, Common::EVENT_SCENE_ERROR_BEFORE_PLAY ) || quest.getSeq() != 1 ||
          !placeItem( 2000616, hit, 4273290, 3 ) || quest.getSeq() != 2 || !placeItem( 2000616, hit ) )
        return failed( __LINE__ );
      for( uint8_t i = 0; i < 5; ++i )
        if( !interact( objectId( 2001984 + i ), 4 + 2 * i ) )
          return failed( __LINE__ );
      if( quest.getUI8BL() != 5 || !trade( npc( 1006241 ), 14 ) || !start( 66335, npc( 1006240 ) ) )
        return failed( __LINE__ );
      pNorth->pushActor( pPlayer );
      scripts.onWithinRange( *pPlayer, 66335, 4299594, 0, 0, 0 );
      if( !claimedOnSpawn( 4299601, 4299594 ) || !defeat( *pNorth, 4299601 ) || !interact( npc( 1007541 ), 4 ) ||
          quest.getUI8BH() != 1 || !trade( npc( 1002780 ), 7 ) )
        return failed( __LINE__ );
      pNorth->removeActor( pPlayer );
      Logger::info( "Highbridge interviews, Wilred rescue and challenge, Fallgourd search and guard passed" );

      quest = World::Quest( 801, 3, 0 );
      if( enter( 154, 4 ) || quest.getSeq() != 3 || !enter( 148, 4 ) ||
          !interact( npc( 1006263 ), 5 ) || !finishTalk( 4259223, 6 ) )
        return failed( __LINE__ );

      moveTo( *lower );
      if( !start( 66345, npc( 1006264 ) ) || !interact( objectId( 2002033 ), 3 ) ||
          !defeat( *lower, 4291279 ) || !defeat( *lower, 4291283 ) || !defeat( *lower, 4291284 ) ||
          lower->getActiveBNpcByLayoutIdAndTriggerOwner( 4291285, pPlayer->getId() ) ||
          !defeat( *lower, 4291274 ) || !defeat( *lower, 4291285 ) || !finishTalk( npc( 1006264 ), 4 ) )
        return failed( __LINE__ );
      moveTo( *pSouth );
      if( !start( 66351, npc( 1006279 ) ) || !interact( objectId( 2002038 ), 3 ) )
        return failed( __LINE__ );
      auto protectedMob = pSouth->getActiveBNpcByLayoutIdAndTriggerOwner( 4292783, pPlayer->getId() );
      if( !protectedMob || protectedMob->getInvincibilityType() != Common::InvincibilityIgnoreDamage )
        return failed( __LINE__ );
      useItem( 2000959, protectedMob->getId(), 0 );
      if( protectedMob->getInvincibilityType() != Common::InvincibilityNone || !defeat( *pSouth, 4292783 ) ||
          !interact( objectId( 2002039 ), 5 ) || quest.getUI8BH() != 1 || !trade( npc( 1006279 ), 8 ) )
        return failed( __LINE__ );
      moveTo( *springs );
      if( !start( 66358, npc( 1004917 ) ) )
        return failed( __LINE__ );
      kill( 356, 307, 1 );
      if( quest.getSeq() != 2 || !interact( objectId( 2002046 ), 2 ) )
        return failed( __LINE__ );
      useItem( 2000645, objectId( 2002046 ), 0 );
      if( quest.getSeq() != 3 || !interact( objectId( 2002576 ), 5 ) || !defeat( *springs, 4293190 ) ||
          quest.getUI8BH() != 1 || !trade( npc( 1004917 ), 8 ) )
        return failed( __LINE__ );
      moveTo( *coast );
      auto& progress = pPlayer->getDutyProgress();
      auto bray = npc( 1006268 );
      if( !start( 66368, npc( 1006266 ) ) || !interact( npc( 1006267 ), 2 ) ||
          !interact( bray, 3, 0, Common::EVENT_SCENE_ERROR_USER_CANCEL ) || quest.getSeq() != 2 ||
          !interact( bray, 3 ) || quest.getSeq() != 3 || !progress.isUnlocked( 8 ) ||
          !interact( bray, 4 ) || quest.getSeq() != 3 || !progress.complete( *pPlayer, 8 ) ||
          quest.getSeq() != 4 || !interact( bray, 5 ) || quest.getUI8BH() != 1 || !trade( npc( 1006266 ), 6 ) )
        return failed( __LINE__ );
      if( !start( 66382, npc( 1006312 ) ) )
        return failed( __LINE__ );
      kill( 136, 396, 5 );
      if( !finishTalk( npc( 1006312 ), 2 ) || !start( 66383, npc( 1006312 ) ) )
        return failed( __LINE__ );
      kill( 117, 352, 4 );
      if( quest.getUI8BH() != 4 || !trade( npc( 1006312 ), 2 ) || !start( 66384, npc( 1006312 ) ) )
        return failed( __LINE__ );
      for( uint8_t i = 0; i < 3; ++i )
        if( !interact( objectId( 2002059 + i ), 2 + i * 2 ) )
          return failed( __LINE__ );
      if( quest.getUI8BH() != 3 || !trade( npc( 1006305 ), 8 ) )
        return failed( __LINE__ );
      Logger::info( "Tidus Slayer waves, Brayflox duty gate, clear, cheese and wine deliveries passed" );
      if( !start( 66386, npc( 1006305 ) ) || !trade( npc( 1006312 ), 2 ) ||
          !interact( objectId( 2002062 ), 5 ) || !defeat( *coast, 4293297 ) ||
          !trade( npc( 1006305 ), 6 ) || quest.getSeq() != 255 || quest.getUI8BH() != 1 )
        return failed( __LINE__ );
      // Reproduce a saved hand-in without wine, cancel the trade and retry.
      quest.setUI8BH( 0 );
      if( !interact( npc( 1006266 ), 8 ) || pPlayer->getEventCount() ||
          quest.getSeq() != 255 || quest.getUI8BH() != 1 || !trade( npc( 1006266 ), 8 ) )
        return failed( __LINE__ );
      if( !start( 66390, npc( 1006266 ) ) || !interact( npc( 1006272 ), 2 ) ||
          !trade( objectId( 2002676 ), 3 ) || !trade( objectId( 2002675 ), 5 ) )
        return failed( __LINE__ );
      for( uint8_t i = 0; i < 3; ++i )
        if( quest.getUI8BH() != 3 - i || !useItem( 2000662, objectId( 2002067 + i ), 14 + i * 2 ) )
          return failed( __LINE__ );
      if( !finishTalk( npc( 1006266 ), 29 ) )
        return failed( __LINE__ );
      quest = World::Quest( 855, 0, 0 );
      if( !interact( npc( 1006676 ), 0, 1 ) )
        return failed( __LINE__ );
      events.handleReturnEventScene( *pPlayer, 66391, 1, 0, 0, {} );
      events.handleReturnEventScene( *pPlayer, 66391, 2, 0, 0, {} );
      if( !interact( npc( 1006314 ), 3 ) ||
          !interact( objectId( 2002598 ), 27, 0, Common::EVENT_SCENE_ERROR_USER_CANCEL ) || quest.getSeq() != 2 ||
          !interact( objectId( 2002598 ), 27 ) || !interact( npc( 1006266 ), 51 ) ||
          interact( npc( 1006266 ), 51 ) || !interact( npc( 1006317 ), 53 ) ||
          !interact( npc( 1006317 ), 54 ) || quest.getUI8AH() != 2 || !interact( npc( 1006318 ), 57 ) ||
          !interact( npc( 1006319 ), 59 ) || !interact( npc( 1006316 ), 55 ) || !finishTalk( npc( 1006676 ), 75 ) )
        return failed( __LINE__ );
      if( !start( 66392, npc( 1006266 ) ) )
        return failed( __LINE__ );
      auto upper = territories.getTerritoryByTypeId( 139 );
      if( !upper )
        return failed( __LINE__ );
      moveTo( *upper );
      for( uint8_t i = 0; i < 3; ++i )
        if( !interact( objectId( 2002083 + i ), 2 + i * 2 ) )
          return failed( __LINE__ );
      if( !finishTalk( npc( 1006341 ), 8 ) || !start( 66393, npc( 1006341 ) ) ||
          !interact( 4293686, 3, 0, Common::EVENT_SCENE_ERROR_USER_CANCEL ) || quest.getSeq() != 1 ||
          !interact( 4293686, 3 ) || quest.getSeq() != 2 || !progress.isUnlocked( 20002 ) )
        return failed( __LINE__ );
      // The duty entrance test already recorded this character's first clear.
      progress.complete( *pPlayer, 20002 );
      if( !finishTalk( npc( 1006343 ), 6 ) )
        return failed( __LINE__ );
      moveTo( *pEast );
      Logger::info( "Company of Heroes banquet, As You Wish and The Navel duty gate passed" );
      if( !start( 66053, npc( 1006343 ) ) || !interact( npc( 1003281 ), 2 ) ||
          enter( 140, 3 ) || quest.getSeq() != 2 || !enter( 212, 3 ) ||
          !interact( 4309225, 8 ) || !finishTalk( npc( 1006355 ), 9 ) )
        return failed( __LINE__ );
      moveTo( *highbridge );
      if( !start( 66407, npc( 1003937 ) ) || quest.getUI8BH() != 1 ||
          !trade( npc( 1006672 ), 2 ) || !trade( npc( 1006672 ), 4 ) )
        return failed( __LINE__ );
      for( bool reverse : { false, true } )
      {
        if( !start( 66408, npc( 1006672 ) ) ||
            !interact( npc( reverse ? 1001679 : 1006357 ), reverse ? 3 : 2 ) ||
            !interact( npc( reverse ? 1006357 : 1001679 ), reverse ? 2 : 3 ) ||
            quest.getUI8B() != 0x11 || !trade( npc( 1006672 ), 4 ) || quest.getSeq() != 255 ||
            quest.getUI8B() || quest.getUI8AH() || quest.getUI8CH() != 1 )
          return failed( __LINE__ );
        if( reverse )
        {
          // Recreate the old hand-in, cancel Eluned's trade, then retry with the repaired horologe.
          quest.setUI8CH( 0 );
          quest.setUI8AH( 1 );
          if( !interact( npc( 1003958 ), 6 ) || pPlayer->getEventCount() || quest.getSeq() != 255 ||
              quest.getUI8AH() || quest.getUI8CH() != 1 )
            return failed( __LINE__ );
        }
        if( !trade( npc( 1003958 ), 6 ) )
          return failed( __LINE__ );
      }
      quest = World::Quest( 881, 0, 0 );
      if( !interact( npc( 1006367 ), 0, 1 ) )
        return failed( __LINE__ );
      events.handleReturnEventScene( *pPlayer, 66417, 1, 0, 0, {} );
      events.handleReturnEventScene( *pPlayer, 66417, 2, 0, 0, {} );
      if( !interact( objectId( 2002104 ), 3 ) || !defeat( *highbridge, 4296986 ) ||
          !trade( npc( 1006367 ), 4 ) || !trade( npc( 1006672 ), 6 ) )
        return failed( __LINE__ );
      if( !start( 66412, npc( 1003958 ) ) || !interact( npc( 1006361 ), 2 ) ||
          !interact( npc( 1006345 ), 4, 0, Common::EVENT_SCENE_ERROR_USER_CANCEL ) || quest.getUI8AL() )
        return failed( __LINE__ );
      for( uint8_t i = 0; i < 4; ++i )
        if( !interact( npc( 1006345 + i ), 4 + 2 * i ) || interact( npc( 1006345 + i ), 4 + 2 * i ) )
          return failed( __LINE__ );
      if( quest.getUI8BH() != 4 || !trade( npc( 1006362 ), 27 ) ||
          !interact( npc( 1006351 ), 36 ) || !interact( npc( 1006344 ), 32 ) ||
          !interact( npc( 1006349 ), 30 ) || !interact( npc( 1006350 ), 34 ) ||
          quest.getUI8BH() != 1 || quest.getUI8BL() != 3 || !trade( npc( 1006362 ), 52 ) ||
          !finishTalk( npc( 1003958 ), 61 ) )
        return failed( __LINE__ );
      if( !start( 66413, npc( 1003958 ) ) || !interact( objectId( 2002103 ), 3 ) ||
          !finishTalk( npc( 1003958 ), 4 ) || !start( 66414, npc( 1003958 ) ) ||
          !interact( npc( 1000580 ), 2, 1 ) )
        return failed( __LINE__ );
      events.handleReturnEventScene( *pPlayer, 66414, 3, 0, 0, {} );
      events.handleReturnEventScene( *pPlayer, 66414, 4, 0, 0, {} );
      if( !finishTalk( npc( 1003958 ), 5 ) || !start( 66054, npc( 1006672 ) ) ||
          !interact( objectId( 2002105 ), 3 ) || !defeat( *highbridge, 4296987 ) ||
          !interact( npc( 1006672 ), 4 ) || !trade( npc( 1006355 ), 5 ) ||
          !start( 66419, npc( 1006355 ) ) || !interact( npc( 1002780 ), 2 ) || !finishTalk( npc( 1006371 ), 3 ) )
        return failed( __LINE__ );
      moveTo( *pEast );
      Logger::info( "Waking Sands, both Drybone branches, Scion recovery and Eyes on Me passed" );
      auto snow = territories.getTerritoryByTypeId( 155 );
      if( !snow )
        return failed( __LINE__ );
      moveTo( *snow );
      if( !start( 66420, npc( 1006371 ) ) || !finishTalk( npc( 1006372 ), 2 ) ||
          !start( 66422, npc( 1006372 ) ) || interact( npc( 1006731 ), 4 ) ||
          !defeat( *snow, 4289905 ) || interact( npc( 1006731 ), 4 ) ||
          !defeat( *snow, 4289901 ) || !interact( npc( 1006731 ), 4 ) ||
          !interact( npc( 1006372 ), 7 ) || !interact( npc( 1006376 ), 8 ) || !finishTalk( npc( 1006377 ), 9 ) )
        return failed( __LINE__ );
      if( !start( 66423, npc( 1006378 ) ) || !interact( npc( 1006379 ), 3 ) ||
          !interact( npc( 1006378 ), 4 ) || !finishTalk( npc( 1006380 ), 5 ) ||
          !start( 66425, npc( 1006380 ) ) || !interact( objectId( 2002110 ), 7 ) ||
          interact( objectId( 2002110 ), 7 ) || interact( objectId( 2002261 ), 4 ) ||
          !defeat( *snow, 4290078 ) || !defeat( *snow, 4290079 ) || !defeat( *snow, 4290080 ) ||
          !interact( objectId( 2002261 ), 4 ) || !interact( objectId( 2002111 ), 5 ) ||
          quest.getSeq() != 255 || quest.getUI8B() != 0x11 || quest.getUI8CH() != 1 || !trade( npc( 1006380 ), 9 ) )
        return failed( __LINE__ );
      if( !start( 66432, npc( 1006384 ) ) || !interact( npc( 1007715 ), 2 ) ||
          !defeat( *snow, 4291426 ) || !defeat( *snow, 4291424 ) || !defeat( *snow, 4291425 ) ||
          !finishTalk( npc( 1006384 ), 3 ) || !start( 66446, npc( 1006384 ) ) ||
          !interact( npc( 1006407 ), 2 ) || !defeat( *snow, 4293113 ) || !interact( npc( 1006408 ), 7 ) ||
          interact( npc( 1006408 ), 7 ) || !interact( npc( 1006410 ), 11 ) || !interact( npc( 1006409 ), 9 ) ||
          !interact( npc( 1006407 ), 14 ) || !finishTalk( npc( 1006384 ), 15 ) )
        return failed( __LINE__ );
      if( !start( 66447, npc( 1006384 ) ) || !interact( npc( 1006412 ), 2 ) ||
          !interact( npc( 1006413 ), 3 ) )
        return failed( __LINE__ );
      const auto beforeSearch = quest;
      if( !interact( objectId( 2002139 ), 10, 0, Common::EVENT_SCENE_ERROR_USER_CANCEL ) ||
          quest.getUI8AH() || quest.getUI8CH() || quest.getBitFlag16( 1 ) ||
          !interact( objectId( 2002141 ), 12 ) || quest.getUI8CH() != 0 || !quest.getBitFlag16( 2 ) ||
          interact( objectId( 2002141 ), 12 ) || !interact( objectId( 2002140 ), 14 ) ||
          quest.getUI8AH() != 2 || quest.getUI8CH() != 1 || !interact( objectId( 2002139 ), 10 ) ||
          quest.getSeq() != 4 || quest.getUI8BH() != 2 )
        return failed( __LINE__ );
      // An older save can have one successful find recorded only in BitFlag8.
      quest = beforeSearch;
      quest.setBitFlag8( 1, true );
      quest.setUI8AH( 1 );
      if( interact( objectId( 2002139 ), 10 ) || !interact( objectId( 2002140 ), 14 ) ||
          quest.getUI8CH() != 2 || quest.getUI8AH() != 2 || !interact( objectId( 2002141 ), 12 ) ||
          quest.getSeq() != 4 || quest.getUI8BH() != 2 )
        return failed( __LINE__ );
      quest.setUI8BH( 1 );
      if( !interact( npc( 1006413 ), 27 ) || quest.getSeq() != 4 || quest.getUI8BH() != 2 ||
          !trade( npc( 1006413 ), 27 ) || quest.getSeq() != 255 || quest.getUI8BH() != 2 )
        return failed( __LINE__ );
      quest.setUI8BH( 0 );
      if( !interact( npc( 1006384 ), 40 ) || quest.getUI8BH() != 2 ||
          !trade( npc( 1006384 ), 40 ) )
        return failed( __LINE__ );
      Logger::info( "Following the Evidence object interactions, cancel restoration and turn-ins passed" );
      if( !start( 66450, npc( 1006430 ) ) || !interact( objectId( 2002409 ), 3 ) ||
          quest.getUI8AL() != 1 || quest.getUI8BH() || quest.getUI8DL() != 1 ||
          interact( objectId( 2002409 ), 3 ) )
        return failed( __LINE__ );
      if( !interact( objectId( 2002410 ), 5 ) || !defeat( *snow, 4293168 ) ||
          !interact( objectId( 2002413 ), 11 ) ||
          !interact( objectId( 2002411 ), 7 ) || !defeat( *snow, 4293169 ) ||
          !interact( objectId( 2002414 ), 13 ) || !defeat( *snow, 4293167 ) ||
          quest.getUI8AH() != 5 || quest.getUI8AL() != 1 || quest.getUI8BH() ||
          quest.getUI8BL() != 1 || quest.getUI8DL() != 2 || quest.getBitFlag8( 4 ) )
        return failed( __LINE__ );
      // Old saves had the first and fifth finds in BH and CH, hiding site 4.
      const auto legacyE = quest.getUI8E();
      const auto legacyF = quest.getUI8F();
      quest.setUI8A( 0x50 );
      quest.setUI8B( 0x10 );
      quest.setUI8C( 0x10 );
      quest.setUI8D( 0 );
      Common::Service< Manager::QuestMgr >::ref().sendQuestsInfo( *pPlayer );
      if( quest.getUI8AL() != 1 || quest.getUI8AH() != 5 || quest.getUI8BL() != 1 ||
          quest.getUI8BH() || quest.getUI8C() || quest.getUI8DL() != 2 ||
          quest.getUI8E() != legacyE || quest.getUI8F() != legacyF || quest.getBitFlag8( 4 ) )
        return failed( __LINE__ );
      if( !interact( objectId( 2002412 ), 9 ) || quest.getSeq() != 255 ||
          quest.getUI8BH() != 3 || !trade( npc( 1006430 ), 15 ) )
        return failed( __LINE__ );
      Logger::info( "Second Lives object interactions, legacy recovery and turn-in passed" );
      // Old routes required both round fossils or every Starlight sentinel.
      // Loading a partial save must only advance a satisfied stage.
      auto refreshQuests = [ & ] { Common::Service< Manager::QuestMgr >::ref().sendQuestsInfo( *pPlayer ); };
      quest = World::Quest( 66272 - 65536, 1, 0 );
      quest.setBitFlag8( 2, true );
      quest.setBitFlag8( 4, true );
      quest.setUI8AL( 1 );
      quest.setUI8BH( 1 );
      refreshQuests();
      if( quest.getSeq() != 1 || !quest.getBitFlag8( 4 ) )
        return failed( __LINE__ );
      quest.setBitFlag8( 6, true );
      quest.setUI8BH( 2 );
      refreshQuests();
      if( quest.getSeq() != 255 || quest.getUI8BH() != 2 || quest.getUI8BL() != 1 || quest.getUI8F() )
        return failed( __LINE__ );
      for( uint32_t id : { 65783u, 65784u, 65785u } )
      {
        quest = World::Quest( static_cast< uint16_t >( id ), 1, 0 );
        quest.setBitFlag8( 4, true );
        refreshQuests();
        refreshQuests();
        if( quest.getSeq() != 2 || quest.getUI8BH() != 1 || quest.getUI8BL() != 1 || quest.getUI8F() )
          return failed( __LINE__ );
        quest = World::Quest( static_cast< uint16_t >( id ), 3, 0 );
        quest.setBitFlag8( 2, true );
        refreshQuests();
        if( quest.getSeq() != 255 || quest.getUI8F() )
          return failed( __LINE__ );
      }
      Logger::info( "Legacy fossil and Starlight objectives recovered on login" );
      if( !start( 66461, npc( 1006445 ) ) )
        return failed( __LINE__ );
      kill( 395, 784, 5 );
      if( !finishTalk( npc( 1006446 ), 2 ) || !start( 66462, npc( 1006447 ) ) ||
          interact( objectId( 2002157 ), 4 ) || !defeat( *snow, 4293211 ) || !defeat( *snow, 4293210 ) ||
          !interact( objectId( 2002157 ), 4 ) || !interact( npc( 1006444 ), 8 ) || !finishTalk( npc( 1006447 ), 9 ) ||
          !start( 66463, npc( 1006448 ) ) || !interact( objectId( 2002158 ), 3 ) || !defeat( *snow, 4293214 ) ||
          !trade( npc( 1006448 ), 4 ) || quest.getUI8CH() != 3 || !trade( npc( 1006451 ), 10 ) ||
          !trade( npc( 1006449 ), 6 ) || !trade( npc( 1006450 ), 8 ) || !interact( npc( 1006448 ), 12 ) ||
          !trade( npc( 1007567 ), 13 ) || !start( 66473, npc( 1006461 ) ) )
        return failed( __LINE__ );
      kill( 132, 114, 6 );
      if( quest.getUI8BH() != 6 || !trade( npc( 1006461 ), 2 ) )
        return failed( __LINE__ );
      Logger::info( "Coerthas rescues, ambushes, distinct turn-ins and Whitebrim branches passed" );
      if( !start( 66515, npc( 1006382 ) ) || !finishTalk( npc( 1006516 ), 2 ) )
        return failed( __LINE__ );
      for( auto [ range, territory ] : std::map< uint32_t, uint16_t >{ { 4332874, 132 }, { 4313619, 331 }, { 4332853, 130 } } )
      {
        auto point = objects.getPopRangeInfo( range );
        if( !point || point->m_territoryTypeId != territory )
          return failed( __LINE__ );
      }
      if( !start( 66488, npc( 1006467 ) ) || !interact( npc( 1006444 ), 2 ) ||
          !interact( npc( 1006490 ), 3 ) || quest.getSeq() != 3 || !progress.isUnlocked( 11 ) )
        return failed( __LINE__ );
      progress.complete( *pPlayer, 11 );
      if( quest.getSeq() != 4 || !enter( 132, 7 ) || !finishTalk( npc( 1006491 ), 8 ) )
        return failed( __LINE__ );
      quest = World::Quest( 519, 1, 0 );
      if( !interact( 4332319, 3 ) || quest.getSeq() != 2 || !progress.isUnlocked( 20003 ) )
        return failed( __LINE__ );
      progress.complete( *pPlayer, 20003 );
      if( quest.getSeq() != 3 || !enter( 130, 7 ) || !finishTalk( npc( 1006730 ), 8 ) )
        return failed( __LINE__ );
      Logger::info( "Stone Vigil and Howling Eye unlock, clear, post-duty scenes and rewards passed" );
      moveTo( *pEast );
    }

    if( !start( 66248, 2339560 ) || !useItem( 2000572, objectId( 2000720 ), 3 ) ||
        useItem( 2000572, objectId( 2000720 ), 3 ) || !useItem( 2000572, objectId( 2000721 ), 5 ) ||
        !useItem( 2000572, objectId( 2000722 ), 7 ) || !finishTalk( 2339560, 8 ) || !start( 66252, 1146491 ) )
      return failed( __LINE__ );
    for( uint8_t i = 0; i < 4; ++i )
    {
      if( !interact( objectId( 2001909 + i ), 3 + i * 2 ) )
        return failed( __LINE__ );
    }
    if( quest.getSeq() != 2 || quest.getUI8BL() != 3 || !interact( 1146491, 10 ) || quest.getSeq() != 2 ||
        !trade( 1146491, 10 ) || !trade( 1146523, 12 ) || !start( 66281, 1146512 ) ||
        !captureIn( *pEast, 1136191, 2000597, 25 ) || !captureIn( *pEast, 1136192, 2000597, 25 ) ||
        !captureIn( *pEast, 2350401, 2000597, 25 ) || quest.getUI8BL() != 3 || !trade( 1146512, 2 ) )
      return failed( __LINE__ );
    Logger::info( "East Shroud quest traps, rooftop searches, deliveries and blood samples passed" );

    moveTo( *pSouth );
    pPlayer->getClassArray().fill( 30 );
    if( !hasOffer( Manager::MapMgr::Quest, 66265, 1146560 ) || hasOffer( Manager::MapMgr::Quest, 66266, 4250404 ) )
      return failed( __LINE__ );
    pPlayer->updateQuestsCompleted( 66265 - 0x10000 );
    if( hasOffer( Manager::MapMgr::Quest, 66265, 1146560 ) || !hasOffer( Manager::MapMgr::Quest, 66266, 4250404 ) ||
        !hasOffer( Manager::MapMgr::All, 66267, 3638452 ) )
      return failed( __LINE__ );
    pPlayer->removeQuestsCompleted( 66265 - 0x10000 );
    Logger::info( "South Shroud quest markers and both No Guts, No Glory follow-ups passed" );

    if( !start( 66263, 1146555 ) || !markedHunt( *pSouth, 4329476, 2000828 ) ||
        !finishTalk( 1146555, 2 ) || !start( 66264, 1146555 ) )
      return failed( __LINE__ );
    kill( 3, 3, 5 );
    kill( 23, 23, 2 );
    const auto treant = objectId( 2002258 );
    if( quest.getSeq() != 2 || quest.getUI8BH() != 4 || !trade( treant, 2 ) || !trade( treant, 4 ) ||
        quest.getSeq() != 4 )
      return failed( __LINE__ );
    events.eventStart( *pPlayer, treant, 66264, Event::EventHandler::Talk, 0, 0 );
    scripts.onEmote( *pPlayer, treant, 66264, 19 );
    events.handleReturnEventScene( *pPlayer, 66264, 9, 0, 0, {} );
    if( !finishTalk( 1146555, 14 ) || !start( 66265, 1146560 ) )
      return failed( __LINE__ );
    kill( 302, 235, 1 );
    if( quest.getUI8AL() )
      return failed( __LINE__ );
    kill( 302, 234, 3 );
    if( !finishTalk( 1146560, 2 ) || !start( 66266, 4250404 ) || !interact( 3679085, 2 ) ||
        !interact( objectId( 2002459 ), 4 ) )
      return failed( __LINE__ );
    for( uint32_t layout : { 4309478, 4309481, 4309485, 4309486, 4309487 } )
    {
      if( !defeat( *pSouth, layout ) )
        return failed( __LINE__ );
    }
    if( !interact( 3679085, 5 ) || !finishTalk( 4250404, 6 ) || !start( 66267, 3638452 ) )
      return failed( __LINE__ );
    constexpr std::array< uint32_t, 8 > potsherds{ 2000727, 2000728, 2000729, 2001184, 2001185, 2001186, 2001187, 2001188 };
    for( uint8_t i = 0; i < potsherds.size(); ++i )
    {
      if( !interact( objectId( potsherds[ i ] ), 3 + i * 2 ) )
        return failed( __LINE__ );
    }
    if( quest.getUI8BH() != 8 || !trade( 3638452, 18 ) || !start( 66275, 1146560 ) ||
        !interact( 4250763, 3 ) || interact( 4250763, 3 ) || !interact( 4250754, 2 ) ||
        !finishTalk( 1146560, 4 ) || !start( 66278, 1146560 ) || !interact( objectId( 2001956 ), 5 ) ||
        !defeat( *pSouth, 4279022 ) || !interact( objectId( 2001955 ), 3 ) || !defeat( *pSouth, 4278617 ) ||
        !finishTalk( 1146560, 6 ) || !start( 66303, 2366522 ) || !interact( 4255843, 2 ) || !finishTalk( 2366522, 3 ) )
      return failed( __LINE__ );
    Logger::info( "South Shroud quest offerings, interviews, hunts and ambushes passed" );

    if( !start( 66304, 4255793 ) || !interact( 4310495, 2 ) )
      return failed( __LINE__ );
    constexpr std::array< uint32_t, 6 > apples{ 2001969, 2001970, 2001971, 2001972, 2002269, 2001973 };
    for( uint8_t i = 0; i < apples.size(); ++i )
    {
      if( !interact( objectId( apples[ i ] ), 4 + i * 2 ) || ( i % 2 && !defeat( *pSouth, 4278319 + i / 2 ) ) )
        return failed( __LINE__ );
    }
    if( quest.getUI8BH() != 6 || !trade( 4310495, 15 ) || !start( 66305, 4310495 ) ||
        !useItem( 2000857, objectId( 2002278 ), 3 ) || quest.getUI8BH() != 1 || !trade( 2048050, 4 ) ||
        !start( 66306, 3861108 ) )
      return failed( __LINE__ );
    kill( 84, 52, 1 );
    kill( 87, 83, 1 );
    kill( 86, 172, 1 );
    if( !finishTalk( 3861108, 2 ) || !start( 66308, 4255754 ) || !finishTalk( 3854667, 2 ) ||
        !start( 66309, 3854667 ) || !interact( objectId( 2002281 ), 5 ) || !interact( objectId( 2001975 ), 3 ) ||
        !interact( objectId( 2002282 ), 7 ) || !trade( objectId( 2001976 ), 8 ) ||
        !interact( 3854668, 10 ) || !trade( 4255754, 11 ) || !start( 66353, 4256141 ) )
      return failed( __LINE__ );
    enter( 4292885, 2 );
    if( !defeat( *pSouth, 4292844 ) || !defeat( *pSouth, 4292847 ) || !interact( 4256156, 4 ) ||
        !trade( 4256141, 9 ) || !start( 66354, 3656491 ) || !interact( objectId( 2002040 ), 3 ) ||
        !interact( objectId( 2002041 ), 5 ) || !defeat( *pSouth, 4334614 ) ||
        !interact( objectId( 2002042 ), 7 ) || !defeat( *pSouth, 4334617 ) || !trade( 3656491, 8 ) )
      return failed( __LINE__ );
    Logger::info( "South Shroud quest apples, spices, trader rescue and lumber passed" );
    moveTo( zone );

    quest = World::Quest( 195, 1, 0 );
    if( !interact( 2552655, 1 ) || quest.getSeq() != 255 || quest.getUI8BH() != 1 ||
        !interact( 1146933, 2 ) || !pPlayer->getEvent( 65731 ) )
      return false;
    events.handleReturnEventScene( *pPlayer, 65731, 97, 0, 0, {} );

    quest = World::Quest( 125, 1, 0 );
    kill( 142, 605, 1 );
    if( quest.getUI8AL() || !interact( 1450121, 1 ) || interact( 1450121, 1 ) || quest.getUI8BH() != 1 )
      return false;
    kill( 142, 120, 7 );
    if( quest.getUI8AL() != 6 || !interact( 1450123, 3 ) || !interact( 1450125, 5 ) ||
        !interact( 2649988, 6 ) || quest.getSeq() != 2 || quest.getUI8BH() != 4 ||
        interact( 1145490, 8 ) || !interact( 1161162, 7 ) || quest.getSeq() != 255 ||
        !interact( 1145490, 8, 1 ) || !pPlayer->getEvent( 65661 ) )
      return false;
    events.handleReturnEventScene( *pPlayer, 65661, 88, 0, 1, { 0 } );
    Logger::info( "Gridania briefing, glimshroom, unique eggs and two-stage delivery passed" );
    return !pPlayer->getEventCount() && quest.getSeq() == 255;
  }
}// namespace Sapphire::World::Tests
