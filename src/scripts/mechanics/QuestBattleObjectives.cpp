#include <ScriptObject.h>

#include <Action/ActionLut.h>
#include <AI/Controller/Controller.h>
#include <Actor/BNpc.h>
#include <Actor/Player.h>
#include <Actor/EventObject.h>
#include <Network/PacketWrappers/EventLogMessagePacket.h>
#include <Encounter/Encounter.h>
#include <Encounter/TimelinePack.h>
#include <Logging/Logger.h>
#include <Manager/ActionMgr.h>
#include <Territory/QuestBattle.h>
#include <Util/UtilMath.h>

using namespace Sapphire;
using namespace Sapphire::World::Encounter;

class QuestBattleObjectives : public ScriptAPI::MechanicScript
{
public:
  void wave( const nlohmann::json& args, TimelinePack& pack, EncounterPtr pEncounter )
  {
    auto pBattle = pEncounter->getTeriPtr()->getAsQuestBattle();
    if( !pBattle || pBattle->getState() != Event::Director::DutyInProgress )
      return;

    auto pPlayer = pBattle->getPlayerPtr();
    if( args.contains( "alsoSpawn" ) )
      for( const auto& event : args.at( "alsoSpawn" ) )
        pEncounter->notifyEvent( event.get< std::string >(), pPlayer );
    pEncounter->notifyEvent( args.at( "event" ).get< std::string >(), pPlayer );

    // Resolve both sides after the whole wave has spawned. A reinforcement can
    // arrive after its intended opponent has fallen.
    for( const auto& [ name, targets ] : args.at( "engage" ).items() )
    {
      auto pNpc = pack.getBNpcByRef( name, pEncounter );
      if( !pNpc )
      {
        Logger::error( "Quest battle {} cannot spawn {}", pBattle->getQuestBattleId(), name );
        pBattle->fail();
        return;
      }
      if( !pNpc->isAlive() )
        continue;

      for( const auto& target : targets )
      {
        Entity::CharaPtr pTarget;
        if( target == "player" )
          pTarget = pPlayer;
        else
          pTarget = pack.getBNpcByRef( target.get< std::string >(), pEncounter );

        if( !pTarget || !pTarget->isAlive() || pNpc->hateListHasActor( pTarget ) )
          continue;

        if( pNpc->getHateList().empty() )
        {
          // A scripted opening target can be deliberately easy to pull off
          // an ally. Seed that entry before aggro starts the combat rotation.
          if( pNpc->getBNpcType() == Common::BNpcType::Enemy && pTarget->isBattleNpc() &&
              args.value( "allowSinglePulls", false ) )
            pNpc->hateListAdd( pTarget, 1 );
          pNpc->aggro( pTarget );
        }
        else
          pNpc->hateListAdd( pTarget, 1 );
      }
    }
  }

  // Keep the escort on its authored route even in solo zones without a navmesh.
  // The next pack waits for arrival, so slow fights cannot race the movement timer.
  void escort( const nlohmann::json& args, TimelinePack& pack, EncounterPtr encounter )
  {
    auto battle = encounter->getTeriPtr()->getAsQuestBattle();
    if( !battle || battle->getState() != Event::Director::DutyInProgress )
      return;

    auto ally = pack.getBNpcByRef( args.at( "actor" ).get< std::string >(), encounter );
    const auto path = args.at( "path" ).get< uint32_t >();
    if( !ally || !ally->isAlive() || !ally->getController() || battle->getServerPathPoints( path ).empty() )
    {
      battle->fail();
      return;
    }

    using Controller = World::AI::Controller::Controller;
    std::weak_ptr< QuestBattle > owner = battle;
    std::weak_ptr< Entity::BNpc > escort = ally;
    const auto sequence = battle->getSequence();
    ally->hateListClear();
    ally->removeFlag( Entity::NoRoam );
    ally->setPathingActive( true );
    ally->getController()->followServerPath( path, Controller::IgnoreNavmesh, {}, [ owner, escort, sequence ] {
      auto duty = owner.lock();
      auto actor = escort.lock();
      if( !actor || !actor->isAlive() || !duty || duty->getState() != Event::Director::DutyInProgress ||
          duty->getSequence() != sequence )
        return;
      actor->setFlag( Entity::NoRoam );
      duty->setSequence( static_cast< uint8_t >( sequence + 1 ) );
    } );
  }

  void formation( const nlohmann::json& args, TimelinePack& pack, EncounterPtr pEncounter )
  {
    auto pBattle = pEncounter->getTeriPtr()->getAsQuestBattle();
    if( !pBattle || pBattle->getState() != Event::Director::DutyInProgress )
      return;

    auto pPlayer = pBattle->getPlayerPtr();
    if( !pPlayer )
      return;

    pEncounter->notifyEvent( args.at( "event" ).get< std::string >(), pPlayer );

    auto collect = [ & ]( const nlohmann::json& names, std::vector< Entity::BNpcPtr >& actors )
    {
      for( const auto& name : names )
      {
        auto pNpc = pack.getBNpcByRef( name.get< std::string >(), pEncounter );
        if( !pNpc )
        {
          Logger::error( "Quest battle {} cannot spawn {}", pBattle->getQuestBattleId(), name.get< std::string >() );
          pBattle->fail();
          return false;
        }
        if( pNpc->isAlive() )
          actors.push_back( pNpc );
      }
      return true;
    };

    std::vector< Entity::BNpcPtr > enemies;
    if( !collect( args.at( "enemies" ), enemies ) )
      return;

    std::vector< Entity::BNpcPtr > allies;
    if( args.contains( "allies" ) && !collect( args.at( "allies" ), allies ) )
      return;

    if( args.contains( "protect" ) )
    {
      for( const auto& name : args.at( "protect" ) )
      {
        auto pAlly = pack.getBNpcByRef( name.get< std::string >(), pEncounter );
        if( !pAlly )
        {
          Logger::error( "Quest battle {} cannot spawn {}", pBattle->getQuestBattleId(), name.get< std::string >() );
          pBattle->fail();
          return;
        }
        if( !pAlly->isAlive() )
        {
          pBattle->fail();
          return;
        }
      }
    }

    auto engage = []( const Entity::BNpcPtr& pSource, const Entity::CharaPtr& pTarget )
    {
      if( !pTarget || !pTarget->isAlive() || pSource->hateListHasActor( pTarget ) )
        return;
      if( pSource->getHateList().empty() )
        pSource->aggro( pTarget );
      else
        pSource->hateListAdd( pTarget, 1 );
    };

    std::vector< Entity::CharaPtr > enemyTargetPool;
    for( const auto& pAlly : allies )
      enemyTargetPool.push_back( pAlly );
    if( pPlayer->isAlive() )
      enemyTargetPool.push_back( pPlayer );

    for( size_t i = 0; i < enemies.size(); ++i )
    {
      const auto& pEnemy = enemies[ i ];
      if( !enemyTargetPool.empty() )
        engage( pEnemy, enemyTargetPool[ i % enemyTargetPool.size() ] );
      if( pPlayer->isAlive() )
        engage( pEnemy, pPlayer );
      for( const auto& pAlly : allies )
        engage( pEnemy, pAlly );
    }

    if( !enemies.empty() )
    {
      for( size_t i = 0; i < allies.size(); ++i )
      {
        const auto& pAlly = allies[ i ];
        engage( pAlly, enemies[ i % enemies.size() ] );
        for( const auto& pEnemy : enemies )
          engage( pAlly, pEnemy );
      }
    }
  }

  void heal( const nlohmann::json& args, TimelinePack& pack, EncounterPtr pEncounter )
  {
    auto pBattle = pEncounter->getTeriPtr()->getAsQuestBattle();
    auto pCaster = pack.getBNpcByRef( args.at( "caster" ).get< std::string >(), pEncounter );
    if( !pBattle || !pCaster || !pCaster->isAlive() || pCaster->getCurrentAction() )
      return;

    if( args.value( "requireSafeCaster", false ) )
    {
      for( const auto& [ id, pNpc ] : pBattle->getBNpcs() )
      {
        if( pNpc->isAlive() && !pNpc->isFriendly( *pCaster ) && pNpc->hateListGetHighest() == pCaster )
          return;
      }
    }

    Entity::CharaPtr pLowest;
    auto threshold = args.at( "belowPercent" ).get< uint32_t >();
    for( const auto& name : args.at( "targets" ) )
    {
      Entity::CharaPtr pTarget;
      if( name == "player" )
        pTarget = pBattle->getPlayerPtr();
      else
        pTarget = pack.getBNpcByRef( name.get< std::string >(), pEncounter );
      if( !pTarget || !pTarget->isAlive() || pTarget->getHpPercent() >= threshold ||
          !pCaster->isFriendly( *pTarget ) || Common::Util::distance( pCaster->getPos(), pTarget->getPos() ) > 30.f )
        continue;

      pLowest = pTarget;
      threshold = pTarget->getHpPercent();
    }
    if( pLowest )
      actionMgr().handleTargetedAction( *pCaster, args.at( "actionId" ).get< uint32_t >(), pLowest->getId(), 0 );
  }

  void lastSupper( const nlohmann::json& args, TimelinePack& pack, EncounterPtr encounter )
  {
    auto caster = pack.getBNpcByRef( args.at( "caster" ).get< std::string >(), encounter );
    auto egi = pack.getBNpcByRef( args.at( "egi" ).get< std::string >(), encounter );
    if( !caster || !caster->isAlive() || !egi || !egi->isAlive() || caster->getCurrentAction() )
      return;

    if( std::min( caster->getHpPercent(), egi->getHpPercent() ) < args.at( "belowPercent" ).get< uint32_t >() )
      actionMgr().handleTargetedAction( *caster, 1348, egi->getId(), 0 );
  }

  void armageddon( const nlohmann::json& args, TimelinePack& pack, EncounterPtr encounter )
  {
    auto caster = pack.getBNpcByRef( args.at( "caster" ).get< std::string >(), encounter );
    auto battle = encounter->getTeriPtr()->getAsQuestBattle();
    if( caster && caster->isAlive() && !caster->getCurrentAction() && battle && battle->getPlayerPtr() )
      actionMgr().handleTargetedAction( *caster, 1349, battle->getPlayerPtr()->getId(), 0, 115 );
  }

  void revealAether( const nlohmann::json& args, TimelinePack&, EncounterPtr encounter )
  {
    auto battle = encounter->getTeriPtr()->getAsQuestBattle();
    const auto index = args.at( "pocket" ).get< uint32_t >();
    if( !battle || index < 1 || index > 6 || battle->getSequence() != index + 1 )
      return;

    auto pocket = battle->getEObjByName( "Aether" + std::to_string( index ) );
    if( !pocket )
    {
      battle->fail();
      return;
    }
    pocket->setHidden( false );
    auto player = battle->getPlayerPtr();
    if( player && index <= 3 )
      battle->queuePacketForZone( *player, Network::Packets::WorldPackets::Server::makeEventLogMessage(
        player->getId(), battle->getDirectorId(), 3278 + index * 2, {} ), true );
  }

  void revealObjective( const nlohmann::json& args, TimelinePack&, EncounterPtr encounter )
  {
    auto battle = encounter->getTeriPtr()->getAsQuestBattle();
    const auto index = args.at( "index" ).get< uint32_t >();
    if( !battle || index < 1 || battle->getSequence() != index + 1 )
      return;

    auto objective = battle->getEObjByName( "Objective" + std::to_string( index ) );
    if( !objective )
    {
      battle->fail();
      return;
    }
    objective->setHidden( false );
  }

  // The comet and pitch have their own combat sources. Neither is a kill objective.
  void flare( const nlohmann::json& args, TimelinePack& pack, EncounterPtr encounter )
  {
    auto battle = encounter->getTeriPtr()->getAsQuestBattle();
    auto boss = pack.getBNpcByRef( "Chalice", encounter );
    if( !battle || !boss || !boss->isAlive() )
      return;

    auto player = battle->getPlayerPtr();
    auto source = pack.getBNpcByRef( args.at( "source" ).get< std::string >(), encounter );
    if( !source || !source->isAlive() || !player || !player->isAlive() )
      return;

    // Keep each follow-up tied to its preceding cast, including across
    // missed casts, a late update and a fresh attempt.
    constexpr uint32_t pitch = 4841, meteor = 4842, impact = 4843, burst = 4844;
    const auto action = args.at( "actionId" ).get< uint32_t >();
    const auto chain = ( action == pitch || action == 962 ) ? pitch : meteor;
    const auto previous = pack.getVar( chain );
    pack.setVar( chain, 0 );
    if( source->getCurrentAction() ||
        ( action == 962 && previous != pitch ) ||
        ( action == impact && previous != meteor ) ||
        ( action == burst && previous != impact ) )
      return;

    if( action == impact || action == 962 )
      source->warpTo( player->getPos() );
    if( action == impact )
      source->removeFlag( Entity::Invisible );
    // The two warnings have cast bars but no direct damage or action script.
    static const World::Action::ActionEntry signal{};
    if( actionMgr().handleTargetedAction( *source, action, source->getId(), 0, args.value( "potency", 0u ),
                                           source == boss ? &signal : nullptr ) )
      pack.setVar( chain, action );
    if( action == burst || ( action == impact && !pack.getVar( chain ) ) )
      source->setFlag( Entity::Invisible );
  }

  void intermission( const nlohmann::json& args, TimelinePack& pack, EncounterPtr pEncounter )
  {
    if( auto pBattle = pEncounter->getTeriPtr()->getAsQuestBattle() )
    {
      pEncounter->removeBNpcs( true );
      if( args.contains( "weather" ) )
        pBattle->setWeatherOverride( static_cast< Common::Weather >( args.at( "weather" ).get< uint8_t >() ) );
      pBattle->playTransition( args.at( "scene" ).get< uint16_t >(), args.at( "sequence" ).get< uint8_t >(),
                               args.value( "warpRange", 0u ) );
    }
  }

  void finish( const nlohmann::json& args, TimelinePack& pack, EncounterPtr pEncounter )
  {
    if( auto pBattle = pEncounter->getTeriPtr()->getAsQuestBattle() )
    {
      // A scheduled victory can coincide with a protected actor dying on the same tick.
      auto requireAlive = [ & ]( const std::string& name )
      {
        auto pActor = pack.getBNpcByRef( name, pEncounter );
        if( pActor && pActor->isAlive() )
          return true;
        pBattle->fail();
        return false;
      };
      if( args.contains( "requireAlive" ) &&
          !requireAlive( args.at( "requireAlive" ).get< std::string >() ) )
        return;
      if( args.contains( "protect" ) )
      {
        for( const auto& name : args.at( "protect" ) )
          if( !requireAlive( name.get< std::string >() ) )
            return;
      }
      if( args.contains( "weather" ) )
        pBattle->setWeatherOverride( static_cast< Common::Weather >( args.at( "weather" ).get< uint8_t >() ) );
      if( args.value( "failed", false ) || !pBattle->getPlayerPtr()->isAlive() )
        pBattle->fail();
      else
        pBattle->success( args.at( "scene" ).get< uint16_t >() );
    }
  }
};

EXPOSE_MECHANIC_SCRIPT(
  QuestBattleObjectives,
  MECHANIC_FUNCTION( wave ),
  MECHANIC_FUNCTION( formation ),
  MECHANIC_FUNCTION( escort ),
  MECHANIC_FUNCTION( heal ),
  MECHANIC_FUNCTION( lastSupper ),
  MECHANIC_FUNCTION( armageddon ),
  MECHANIC_FUNCTION( revealAether ),
  MECHANIC_FUNCTION( revealObjective ),
  MECHANIC_FUNCTION( flare ),
  MECHANIC_FUNCTION( intermission ),
  MECHANIC_FUNCTION( finish )
);
