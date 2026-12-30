#include <Quest/Relic.h>
#include <Logging/Logger.h>
#include <Exd/ExdData.h>

#include <watchdog/Watchdog.h>
#include <Service.h>

#include "Territory/Territory.h"
#include "Territory/InstanceContent.h"
#include "Territory/QuestBattle.h"
#include "Territory/InstanceObjectCache.h"
#include "Actor/Player.h"
#include "Actor/EventObject.h"
#include "Actor/BNpc.h"
#include "WorldServer.h"
#include "Event/EventHandler.h"
#include "Event/EventDefs.h"
#include "Action/Action.h"

#include "Manager/EventMgr.h"
#include "Manager/PlayerMgr.h"
#include "Manager/TerritoryMgr.h"

#include "StatusEffect/StatusEffect.h"

#include "Network/PacketWrappers/ServerNoticePacket.h"

#include "Script/ScriptMgr.h"

#include "NativeScriptMgr.h"
#include "WorldServer.h"

#include "Quest/BattleLeve.h"
#include "Quest/Quest.h"
#include "Quest/QuestRequirements.h"
#include "Manager/MapMgr.h"

#include <datReader/DatCategories/bg/lgb.h>

using namespace Sapphire::World::Manager;
// enable the ambiguity fix for every platform to avoid #define nonsense
#define WIN_AMBIGUITY_FIX

namespace fs = std::filesystem;

// Script ownership follows the instance created by the server. Palace can
// present a different ten-floor duty to the client while reusing f1c1.
static uint32_t instanceScriptId( const Sapphire::InstanceContent& instance )
{
  return ( static_cast< uint32_t >( Sapphire::Event::Director::InstanceContent ) << 16 ) |
         instance.getInstanceContentId();
}

Sapphire::Scripting::ScriptMgr::ScriptMgr() :
  ScriptMgr( createNativeScriptMgr( Common::Service< World::WorldServer >::ref().getConfig().scripts.cachePath ) )
{
}

Sapphire::Scripting::ScriptMgr::ScriptMgr( std::shared_ptr< NativeScriptMgr > nativeScriptMgr ) :
  m_nativeScriptMgr( std::move( nativeScriptMgr ) ),
  m_firstScriptChangeNotificiation( false )
{
}

Sapphire::Scripting::ScriptMgr::~ScriptMgr()
{
  stopWatchingDirectories();
}

void Sapphire::Scripting::ScriptMgr::stopWatchingDirectories()
{
  if( !m_watchingDirectories )
    return;

  Watchdog::unwatchAll();
  m_watchingDirectories = false;
}

void Sapphire::Scripting::ScriptMgr::shutdown()
{
  // Stop watching for changes and unload scripts
  stopWatchingDirectories();
  if( m_nativeScriptMgr )
  {
    m_nativeScriptMgr->unloadAll();
  }
  // Reset flag so next init ignores the first Watchdog burst again
  m_firstScriptChangeNotificiation = false;
}

void Sapphire::Scripting::ScriptMgr::update()
{
  m_nativeScriptMgr->processLoadQueue();
}

bool Sapphire::Scripting::ScriptMgr::init()
{
  std::set< std::string > files;
  auto& server = Common::Service< World::WorldServer >::ref();

  auto status = loadDir( server.getConfig().scripts.path, files, m_nativeScriptMgr->getModuleExtension() );

  if( !status )
  {
    Logger::error(
      "ScriptMgr: failed to load modules, the server will not function correctly without scripts loaded." );
    return false;
  }

  uint32_t scriptsFound = 0;
  uint32_t scriptsLoaded = 0;

  for( auto itr = files.begin(); itr != files.end(); ++itr )
  {
    auto& path = *itr;

    scriptsFound++;

    if( m_nativeScriptMgr->loadScript( path ) )
      scriptsLoaded++;
  }

  Logger::info( "ScriptMgr: Loaded {0}/{1} modules", scriptsLoaded, scriptsFound );

  watchDirectories();

  return true;
}

void Sapphire::Scripting::ScriptMgr::watchDirectories()
{
  auto& server = Common::Service< World::WorldServer >::ref();
  auto shouldWatch = server.getConfig().scripts.hotSwap;
  if( !shouldWatch )
    return;

  Watchdog::watchMany( server.getConfig().scripts.path + "*" +
                       m_nativeScriptMgr->getModuleExtension(),
                       [ this ]( const std::vector< ci::fs::path >& paths )
                       {
                         if( !m_firstScriptChangeNotificiation )
                         {
                           // for whatever reason, the first time this runs, it detects every file as changed
                           // so we're always going to ignore the first notification
                           m_firstScriptChangeNotificiation = true;
                           return;
                         }

                         for( const auto& path : paths )
                         {
                           if( m_nativeScriptMgr->isModuleLoaded( path.stem().string() ) )
                           {
                             Logger::debug( "Reloading changed script: {0}", path.stem().string() );

                             m_nativeScriptMgr->queueScriptReload( path.stem().string() );
                           }
                           else
                           {
                             Logger::debug( "Loading new script: {0}", path.stem().string() );

                             m_nativeScriptMgr->loadScript( path.string() );
                           }
                         }
                       } );
  m_watchingDirectories = true;
}

bool Sapphire::Scripting::ScriptMgr::loadDir( const std::string& dirname, std::set< std::string >& files,
                                              const std::string& ext )
{
  Logger::info( "ScriptMgr: loading scripts from: {0}", dirname );

  if( !fs::exists( dirname ) )
  {
    Logger::error( "ScriptMgr: scripts directory doesn't exist" );
    return false;
  }

  fs::path targetDir( dirname );

  fs::directory_iterator iter( targetDir );

  for( const auto& i : iter )
  {
    if( fs::is_regular_file( i ) && fs::path( i ).extension() == ext )
    {
      files.insert( fs::path( i ).string() );
    }
  }

  if( !files.empty() )
    return true;
  else
  {
    Logger::error( "ScriptMgr: couldn't find any script modules" );
    return false;
  }
}

void Sapphire::Scripting::ScriptMgr::onPlayerFirstEnterWorld( Entity::Player& player )
{
  //   try
  //   {
  //      std::string test = m_onFirstEnterWorld( player );
  //   }
  //   catch( const std::exception &e )
  //   {
  //      std::string what = e.what();
  //   }
}

bool Sapphire::Scripting::ScriptMgr::onTalk( Entity::Player& player, uint64_t actorId, uint32_t eventId )
{
  if( eventId == World::BattleLeve::DirectorId )
    return World::BattleLeve::onTalk( player, actorId );
  auto eventType = static_cast< uint16_t >( eventId >> 16 );
  auto& exdData = Common::Service< Data::ExdData >::ref();
  if( eventType == Event::EventHandler::EventHandlerType::Quest )
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::QuestScript >( eventId );
    if( !script )
    {
      auto questInfo = exdData.getRow< Excel::Quest >( eventId );
      if( questInfo )
      {
        World::Manager::PlayerMgr::sendUrgent( player, "Quest not implemented: {0} ({1})",
                                               questInfo->getString( questInfo->data().Text.Name ), eventId );
        return false;
      }
    }

    auto& pEventMgr = Common::Service< World::Manager::EventMgr >::ref();
    auto actor = pEventMgr.getActorBaseId( static_cast< uint32_t >( actorId ) );

    auto questId = static_cast< uint16_t >( eventId );
    if( player.hasQuest( eventId ) )
    {
      World::Quest preQ;
      auto questIdx = player.getQuestIndex( questId );
      auto& quest = player.getQuestByIndex( questIdx );
      preQ = quest;
      script->onTalk( quest, player, actor );
      if( quest != preQ )
        player.updateQuest( quest );
    }
    else
    {
      auto pQuest = exdData.getRow< Excel::Quest >( eventId );
      if( !pQuest )
        return false;
      auto& row = pQuest->data();
      std::string reason;
      auto& maps = Common::Service< World::Manager::MapMgr >::ref();
      const auto offer = maps.questOfferState( player, eventId, actor, row, &reason );
      if( offer == Event::EventHandler::QuestAvailability::Invisible )
      {
        // A stale marker must not bypass a branch prerequisite or reopen
        // a completed post-ARR quest. Both 3.3 replacement hunts use GaiUsx.
        const std::string name = pQuest->getString( row.Script );
        if( name.rfind( "GaiUse", 0 ) == 0 || name.rfind( "GaiUsx", 0 ) == 0 || eventId == 67116 ||
            World::QuestRequirements::isTribalQuest( eventId, row.BeastTribe ) || World::Relic::isQuest( eventId ) )
          return false;
        const bool introduction = row.Header == static_cast< uint16_t >( Common::UnlockEntry::GearSets );
        if( introduction && !player.hasReward( Common::UnlockEntry::GearSets ) )
        {
          if( row.Client != actor || player.isQuestCompleted( eventId ) )
            return false;
          // The client returns a positive answer even when explaining the level 10 requirement.
          // Play the explanation without binding the callback that completes the introduction.
          pEventMgr.playQuestScene( player, eventId, 0, HIDE_HOTBAR | DISABLE_SKIP );
          return true;
        }
        // The introductions hide their map icons even after the player qualifies.
        if( ( introduction || World::QuestRequirements::isGuildEnrollment( row ) ) &&
            ( row.Client != actor || !maps.canAcceptQuest( player, eventId, row ) ) )
          return false;
      }
      if( offer == Event::EventHandler::QuestAvailability::Locked )
      {
        PlayerMgr::sendServerNotice( player, "{}: {}", pQuest->getString( row.Text.Name ),
                                     reason.empty() ? "Quest requirements not met." : reason );
        // Show only the offer. Even a positive reply must not run the acceptance script.
        pEventMgr.playQuestScene( player, eventId, 0, HIDE_HOTBAR | DISABLE_SKIP );
        return true;
      }
      // A talk packet can arrive with an old or missing map marker.
      if( eventId == World::QuestRequirements::SylphManagement || World::QuestRequirements::isJobUnlock( row ) ||
          ( row.ClassJobUnlock && ( row.ClassJob != 1 || row.ClassJobUnlockFlag == 4 ) ) )
      {
        if( !maps.canAcceptQuest( player, eventId, row ) )
          return false;
      }
      else if( row.ClassJob2 > 1 && !World::QuestRequirements::meetsClassLevel( row, player ) )
        return false;

      auto newQuest = World::Quest( questId, 0, 0 );
      script->onTalk( newQuest, player, actor );
    }
    return true;
  }

  // all other types....

  // check if the actor is an eobj and call its script if we have one
  auto& teriMgr = Common::Service< World::Manager::TerritoryMgr >::ref();
  auto zone = teriMgr.getTerritoryByGuId( player.getTerritoryId() );
  if( auto eobj = zone ? zone->getEObj( static_cast< uint32_t >( actorId ) ) : nullptr )
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::EventObjectScript >( eobj->getBaseId() );
    if( script )
    {
      script->onTalk( eventId, player, *eobj );
      return true;
    }

    if( auto instance = zone->getAsInstanceContent() )
    {
      auto instanceScript = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::InstanceContentScript >(
        instanceScriptId( *instance ) );
      if( instanceScript )
      {
        instanceScript->onTalk( *instance, player, *eobj, eventId );
        return true;
      }
    }
  }

  // check for a direct eventid match first, otherwise default to base type
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::EventScript >( eventId );
  if( script )
  {
    script->onTalk( eventId, player, actorId );
    return true;
  }
  script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::EventScript >( eventId & 0xFFFF0000 );
  if( script )
  {
    script->onTalk( eventId, player, actorId );
    return true;
  }
  if( eventType == Event::EventHandler::EventHandlerType::GuildLeveAssignment )
    return World::BattleLeve::openAssignment( player, actorId, eventId );

  // fallthrough to instance content check
  // todo: this zone check might fumbling it. need testing
  if( auto instance = zone ? zone->getAsInstanceContent() : nullptr )
  {
    auto instanceScript = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::InstanceContentScript >( instanceScriptId( *instance ) );
    if( instanceScript )
    {
      instanceScript->onTalk( *instance, player, eventId, actorId );
      return true;
    }
  }

  return false;
}

bool Sapphire::Scripting::ScriptMgr::onYield( Entity::Player& player, uint32_t eventId, uint16_t sceneId,
                                              uint8_t resumeId,
                                              const std::string& resultString, uint64_t resultInt )
{
  auto eventType = static_cast< uint16_t >( eventId >> 16 );
  auto& exdData = Common::Service< Data::ExdData >::ref();
  if( eventType == Event::EventHandler::EventHandlerType::Quest )
  {
    Logger::error( "Yield unimplemented for EventHandlerType::Quest!" );
    return false;
  }

  // check for a direct eventid match first, otherwise default to base type
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::EventScript >( eventId );
  if( script )
  {
    script->onYield( eventId, sceneId, resumeId, player, resultString, resultInt );
    return true;
  }
  else
  {
    script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::EventScript >( eventId & 0xFFFF0000 );
    if( !script )
      return false;

    script->onYield( eventId, sceneId, resumeId, player, resultString, resultInt );
    return true;
  }
}

bool Sapphire::Scripting::ScriptMgr::onEnterTerritory( Entity::Player& player, uint32_t eventId, uint16_t param1,
                                                       uint16_t param2 )
{
  const auto eventType = static_cast< uint16_t >( eventId >> 16 );

  if( eventType == Event::EventHandler::EventHandlerType::Quest )
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::QuestScript >( eventId );
    if( !script )
      return false;
    if( player.hasQuest( eventId ) )
    {
      auto idx = player.getQuestIndex( eventId );
      auto& quest = player.getQuestByIndex( idx );
      script->onEnterTerritory( quest, player, param1, param2 );
    }
  }
  else
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::EventScript >( eventId );
    if( !script )
      return false;
    script->onEnterTerritory( player, eventId, param1, param2 );
  }

  return true;
}

bool Sapphire::Scripting::ScriptMgr::onWithinRange( Entity::Player& player, uint32_t eventId, uint32_t param1, float x,
                                                    float y, float z )
{
  const auto eventType = static_cast< uint16_t >( eventId >> 16 );
  auto& pEventMgr = Common::Service< World::Manager::EventMgr >::ref();

  if( eventType == Event::EventHandler::EventHandlerType::Quest )
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::QuestScript >( eventId );
    if( !script )
      return false;
    if( player.hasQuest( eventId ) )
    {
      auto idx = player.getQuestIndex( eventId );
      auto& quest = player.getQuestByIndex( idx );
      World::Quest preQ = quest;
      script->onWithinRange( quest, player, eventId, param1, x, y, z );
      if( quest != preQ )
        player.updateQuest( quest );
    }
  }
  else if( auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::EventScript >( eventId ) )
  {
    script->onWithinRange( player, eventId, param1, x, y, z );
  }
  else if( auto script = m_nativeScriptMgr->getScript<
    Sapphire::ScriptAPI::ZoneScript >( player.getTerritoryTypeId() ) )
  {
    script->onWithinRange( player, eventId, param1, x, y, z );
  }
  else
  {
    return false;
  }

  return true;
}

bool Sapphire::Scripting::ScriptMgr::onOutsideRange( Entity::Player& player, uint32_t eventId, uint32_t param1, float x,
                                                     float y, float z )
{
  const auto eventType = static_cast< uint16_t >( eventId >> 16 );
  auto& pEventMgr = Common::Service< World::Manager::EventMgr >::ref();

  if( eventType == Event::EventHandler::EventHandlerType::Quest )
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::QuestScript >( eventId );
    if( !script )
      return false;
    if( player.hasQuest( eventId ) )
    {
      auto idx = player.getQuestIndex( eventId );
      auto& quest = player.getQuestByIndex( idx );
      World::Quest preQ = quest;
      script->onOutsideRange( quest, player, eventId, param1, x, y, z );
      if( quest != preQ )
        player.updateQuest( quest );
    }
  }
  else
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::EventScript >( eventId );
    if( !script )
      return false;
    script->onOutsideRange( player, eventId, param1, x, y, z );
  }

  return true;
}

bool Sapphire::Scripting::ScriptMgr::onEmote( Entity::Player& player, uint64_t actorId, uint32_t eventId,
                                              uint8_t emoteId )
{
  if( eventId == World::BattleLeve::DirectorId )
    return World::BattleLeve::onEmote( player, actorId, emoteId );

  const auto eventType = static_cast< uint16_t >( eventId >> 16 );

  auto& pEventMgr = Common::Service< World::Manager::EventMgr >::ref();
  auto actor = pEventMgr.getActorBaseId( static_cast< uint32_t >( actorId ) );
  if( eventType == Event::EventHandler::EventHandlerType::Quest )
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::QuestScript >( eventId );
    if( !script )
      return false;
    if( player.hasQuest( eventId ) )
    {
      auto idx = player.getQuestIndex( eventId );
      auto& quest = player.getQuestByIndex( idx );
      World::Quest preQ = quest;
      script->onEmote( quest, actor, emoteId, player );
      if( quest != preQ )
        player.updateQuest( quest );
    }
  }
  else
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::EventScript >( eventId );
    if( !script )
      return false;
    script->onEmote( actor, eventId, emoteId, player );
  }

  return true;
}

bool Sapphire::Scripting::ScriptMgr::onEventHandlerReturn( Entity::Player& player, uint32_t eventId, uint16_t subEvent,
                                                           uint16_t param1, uint16_t param2,
                                                           uint16_t param3 )
{
  return false;
}

bool Sapphire::Scripting::ScriptMgr::onEventHandlerTradeReturn( Entity::Player& player, uint32_t eventId,
                                                                uint16_t subEvent, uint16_t param, uint32_t catalogId )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::EventScript >( eventId );
  if( script )
  {
    script->onEventHandlerTradeReturn( player, eventId, subEvent, param, catalogId );
    return true;
  }

  return false;
}

bool Sapphire::Scripting::ScriptMgr::onEventItem( Entity::Player& player, uint32_t eventItemId, uint32_t eventId,
                                                  uint64_t targetId )
{
  auto& eventMgr = Common::Service< World::Manager::EventMgr >::ref();
  std::string eventName = "onEventItem";
  std::string objName = eventMgr.getEventName( eventId );
  PlayerMgr::sendDebug( player, "Calling: {0}.{1} - {2}", objName, eventName, eventId );

  auto& pEventMgr = Common::Service< World::Manager::EventMgr >::ref();
  auto actor = pEventMgr.getActorBaseId( static_cast< uint32_t >( targetId ) );

  auto eventType = static_cast< uint16_t >( eventId >> 16 );
  auto& exdData = Common::Service< Data::ExdData >::ref();
  if( eventType == Event::EventHandler::EventHandlerType::Quest )
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::QuestScript >( eventId );
    if( script )
    {
      auto questId = static_cast< uint16_t >( eventId );
      if( player.hasQuest( eventId ) )
      {
        World::Quest preQ;
        auto questIdx = player.getQuestIndex( questId );
        auto& quest = player.getQuestByIndex( questIdx );
        preQ = quest;
        script->onEventItem( quest, player, actor );
        if( quest != preQ )
          player.updateQuest( quest );
        return true;
      }
    }
  }

  return false;
}

bool Sapphire::Scripting::ScriptMgr::onEventGroundItem( Entity::Player& player, uint32_t eventItemId, uint32_t eventId,
                                                        Common::Vector3 pos )
{
  auto& eventMgr = Common::Service< World::Manager::EventMgr >::ref();
  std::string eventName = "onEventGroundItem";
  std::string objName = eventMgr.getEventName( eventId );
  PlayerMgr::sendDebug( player, "Calling: {0}.{1} - {2}", objName, eventName, eventId );

  auto& pEventMgr = Common::Service< World::Manager::EventMgr >::ref();

  auto eventType = static_cast< uint16_t >( eventId >> 16 );
  auto& exdData = Common::Service< Data::ExdData >::ref();
  if( eventType == Event::EventHandler::EventHandlerType::Quest )
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::QuestScript >( eventId );
    if( script )
    {
      auto questId = static_cast< uint16_t >( eventId );
      if( player.hasQuest( eventId ) )
      {
        World::Quest preQ;
        auto questIdx = player.getQuestIndex( questId );
        auto& quest = player.getQuestByIndex( questIdx );
        preQ = quest;
        script->onEventGroundItem( quest, player, pos );
        if( quest != preQ )
          player.updateQuest( quest );
        return true;
      }
    }
  }

  return false;
}

void Sapphire::Scripting::ScriptMgr::onNpcTriggerOwnerDeaggro( const World::Notifications::NpcTriggerOwnerDeaggro& event )
{
  auto& player = event.player;
  auto& bnpc = event.npc;
  auto& eventMgr = Common::Service< World::Manager::EventMgr >::ref();

  for( size_t i = 0; i < 30; i++ )
  {
    auto quest = player.getQuestByIndex( static_cast< uint16_t >( i ) );
    if( quest.getId() == 0 )
      continue;

    uint32_t questId = quest.getId() | Event::EventHandler::EventHandlerType::Quest << 16;

    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::QuestScript >( questId );
    if( script )
    {
      std::string objName = eventMgr.getEventName( questId );

      PlayerMgr::sendDebug( player, "Calling: {0}.onTriggerOwnerDeaggro layoutId#{1}", objName, bnpc.getLayoutId() );

      World::Quest preQ = quest;
      script->onTriggerOwnerDeaggro( quest, bnpc, player );
      if( quest != preQ )
        player.updateQuest( quest );
    }
  }
}

namespace Sapphire::Scripting
{
  namespace
  {
    template< typename Callback >
    void forEachActiveQuest( NativeScriptMgr& scripts, Entity::Player& player, Callback callback )
    {
      for( auto& quest : player.getQuestArrayRef() )
      {
        if( !quest.getId() )
          continue;

        const uint32_t id = quest.getId() | Event::EventHandler::EventHandlerType::Quest << 16;
        auto script = scripts.getScript< ScriptAPI::QuestScript >( id );
        if( !script )
          continue;

        const auto previous = quest;
        callback( *script, quest );
        if( quest.getId() == previous.getId() && quest != previous )
          player.updateQuest( quest );
      }
    }
  }// namespace

  void ScriptMgr::onMateriaMelded( const World::Notifications::MateriaMelded& event )
  {
    forEachActiveQuest( *m_nativeScriptMgr, event.player, [&]( auto& script, auto& quest ) {
      script.onMateriaMelded( quest, event.player, event.itemId, event.materiaId );
    } );
  }

  void ScriptMgr::onFateCredited( const World::Notifications::FateCredited& event )
  {
    forEachActiveQuest( *m_nativeScriptMgr, event.player, [&]( auto& script, auto& quest ) {
      script.onFateCredited( quest, event.player, event.fateId );
    } );
  }
}// namespace Sapphire::Scripting

void Sapphire::Scripting::ScriptMgr::onBNpcKill( const World::Notifications::NpcKillCredited& event )
{
  auto& player = event.player;
  auto& bnpc = event.npc;
  auto& eventMgr = Common::Service< World::Manager::EventMgr >::ref();

  // Shared kill credit must not advance another player's private objective.
  if( bnpc.getTriggerOwnerId() && bnpc.getTriggerOwnerId() != player.getId() )
    return;

  // loop through all active quests and try to call available onBNpcKill callbacks
  for( size_t i = 0; i < 30; i++ )
  {
    auto quest = player.getQuestByIndex( static_cast< uint16_t >( i ) );
    if( quest.getId() == 0 )
      continue;

    uint32_t questId = quest.getId() | Event::EventHandler::EventHandlerType::Quest << 16;

    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::QuestScript >( questId );
    if( script )
    {
      std::string objName = eventMgr.getEventName( questId );

      PlayerMgr::sendDebug( player, "Calling: {0}.onBnpcKill nameId#{1}", objName, bnpc.getBNpcNameId() );


      World::Quest preQ = quest;
      script->onBNpcKill( quest, bnpc, player );
      if( quest != preQ )
      {
        const auto progress = player.getQuestNotices( static_cast< uint8_t >( i ) ).killProgress(
          preQ, quest, bnpc.getBNpcBaseId(), bnpc.getBNpcNameId(), bnpc.getLayoutId() );
        if( progress.count )
          eventMgr.sendEventNotice( player, questId, progress.todo, 2, progress.count, progress.total );
        player.updateQuest( quest );
      }
    }
  }
}

void Sapphire::Scripting::ScriptMgr::onPlayerDeath( const World::Notifications::PlayerDied& event )
{
  auto& player = event.player;

  // loop through all active quests and try to call available onPlayerDeath callbacks
  for( size_t i = 0; i < 30; i++ )
  {
    auto quest = player.getQuestByIndex( static_cast< uint16_t >( i ) );
    if( quest.getId() == 0 )
      continue;

    uint32_t questId = quest.getId() | Event::EventHandler::EventHandlerType::Quest << 16;

    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::QuestScript >( questId );
    if( script )
    {
      PlayerMgr::sendDebug( player, "Calling quest {0}.onPlayerDeath for {1}", questId, player.getName() );

      World::Quest preQ = quest;
      script->onPlayerDeath( quest, player );
      if( quest != preQ )
        player.updateQuest( quest );
    }
  }
}

void Sapphire::Scripting::ScriptMgr::onPlayerEventObjectHit( const World::Notifications::PlayerEventObjectHit& event )
{
  auto& player = event.player;
  auto& eventMgr = Common::Service< World::Manager::EventMgr >::ref();
  const auto actor = eventMgr.getActorBaseId( static_cast< uint32_t >( event.targetId ) );

  for( size_t i = 0; i < 30; i++ )
  {
    auto quest = player.getQuestByIndex( static_cast< uint16_t >( i ) );
    if( quest.getId() == 0 )
      continue;

    uint32_t questId = quest.getId() | Event::EventHandler::EventHandlerType::Quest << 16;

    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::QuestScript >( questId );
    if( script )
    {
      std::string objName = eventMgr.getEventName( questId );

      PlayerMgr::sendDebug( player, "Calling: {0}.onEObjHit actorId#{1}, questId#{2}", objName, actor, quest.getId() );

      World::Quest preQ = quest;
      script->onEObjHit( quest, player, actor, event.actionId );
      if( quest != preQ )
        player.updateQuest( quest );
    }
  }
}

bool Sapphire::Scripting::ScriptMgr::canCast( const World::Action::Action& action )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::ActionScript >( action.getId() );
  return !script || script->canCast( action );
}

bool Sapphire::Scripting::ScriptMgr::onExecute( World::Action::Action& action )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::ActionScript >( action.getId() );

  if( script )
  {
    script->onExecute( action );
    return true;
  }
  return false;
}

bool Sapphire::Scripting::ScriptMgr::onAfterBuildEffect( World::Action::Action& action )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::ActionScript >( action.getId() );

  if( script )
    script->onAfterBuildEffect( action );

  // The client reports event object hits. Battle NPCs use the targets resolved
  // by the server, so a selected target or interrupted cast cannot give credit.
  auto pSource = action.getSourceChara();
  auto pPlayer = pSource ? pSource->getAsPlayer() : nullptr;
  const auto& targets = action.getHitCharas();
  if( !pPlayer || std::none_of( targets.begin(), targets.end(), []( const auto& pTarget ) {
        return pTarget && pTarget->isBattleNpc();
      } ) )
    return script != nullptr;

  auto& exd = Common::Service< Data::ExdData >::ref();
  for( auto& quest : pPlayer->getQuestArrayRef() )
  {
    if( !quest.getId() )
      continue;

    const uint32_t id = quest.getId() | Event::EventHandler::EventHandlerType::Quest << 16;
    auto row = exd.getRow< Excel::Quest >( id );
    if( !row )
      continue;

    for( const auto& listener : row->data().EventListener )
    {
      if( listener.Sequence != quest.getSeq() || listener.Event != Event::EventHandler::ActionResult )
        continue;

      auto questScript = m_nativeScriptMgr->getScript< ScriptAPI::QuestScript >( id );
      if( !questScript )
        break;

      for( const auto& pTarget : targets )
      {
        auto pNpc = pTarget ? pTarget->getAsBNpc() : nullptr;
        if( !pNpc || pNpc->getBNpcBaseId() != listener.Listener ||
            ( pNpc->getTriggerOwnerId() && pNpc->getTriggerOwnerId() != pPlayer->getId() ) )
          continue;

        const auto previous = quest;
        questScript->onEObjHit( quest, *pPlayer, listener.Listener, action.getId() );
        if( quest != previous )
          pPlayer->updateQuest( quest );
        if( quest.getSeq() != previous.getSeq() )
          break;
      }
    }
  }
  return script != nullptr;
}

bool Sapphire::Scripting::ScriptMgr::onInterrupt( World::Action::Action& action )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::ActionScript >( action.getId() );

  if( script )
  {
    script->onInterrupt( action );
    return true;
  }
  return false;
}

bool Sapphire::Scripting::ScriptMgr::onBeforeBootstrap( World::Action::Action& action )
{
  if( !m_nativeScriptMgr )
  {
    // Defensive: scripts system not initialized yet
    return false;
  }

  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::ActionScript >( action.getId() );

  if( script )
  {
    script->onBeforeBootstrap( action );
    return true;
  }

  return false;
}

bool Sapphire::Scripting::ScriptMgr::onStart( World::Action::Action& action )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::ActionScript >( action.getId() );

  if( script )
  {
    script->onStart( action );
    return true;
  }

  return false;
}

void Sapphire::Scripting::ScriptMgr::onStatusEffectApplied( const World::Notifications::StatusEffectApplied& event )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::StatusEffectScript >( event.effectId );
  if( script )
  {
    if( event.target.isPlayer() )
      PlayerMgr::sendDebug( *event.target.getAsPlayer(), "Calling status receive for statusid#{0}", event.effectId );

    script->onApply( event.target );
  }
}

bool Sapphire::Scripting::ScriptMgr::onStatusTick( Entity::CharaPtr pActor,
                                                   Sapphire::StatusEffect::StatusEffect& effect )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::StatusEffectScript >( effect.getId() );
  if( script )
  {
    script->onTick( *pActor, effect );
    return true;
  }

  return false;
}

void Sapphire::Scripting::ScriptMgr::onStatusEffectRemoving( const World::Notifications::StatusEffectRemoving& event )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::StatusEffectScript >( event.effectId );
  if( script )
  {
    if( event.target.isPlayer() )
      PlayerMgr::sendDebug( *event.target.getAsPlayer(), "Calling status timeout for statusid#{0}", event.effectId );

    script->onExpire( event.target );
  }
}

bool Sapphire::Scripting::ScriptMgr::onPlayerHit( Entity::CharaPtr& pHitChara,
                                                  Sapphire::StatusEffect::StatusEffect& effect )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::StatusEffectScript >( effect.getId() );
  if( script )
  {
    script->onPlayerHit( *pHitChara, effect );
    return true;
  }

  return false;
}

bool Sapphire::Scripting::ScriptMgr::onZoneInit( const Territory& zone )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::ZoneScript >( zone.getTerritoryTypeId() );
  if( script )
  {
    script->onZoneInit();
    return true;
  }

  return false;
}

bool Sapphire::Scripting::ScriptMgr::onInstanceInit( InstanceContent& instance )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::InstanceContentScript >( instanceScriptId( instance ) );

  if( script )
  {
    script->onInit( instance );

    return true;
  }

  return false;
}

void Sapphire::Scripting::ScriptMgr::onInstanceReset( const World::Notifications::InstanceReset& event )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::InstanceContentScript >( instanceScriptId( event.instance ) );
  if( script )
    script->onReset( event.instance );
}

bool Sapphire::Scripting::ScriptMgr::onInstanceUpdate( InstanceContent& instance, uint64_t tickCount )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::InstanceContentScript >( instanceScriptId( instance ) );

  if( script )
  {
    script->onUpdate( instance, tickCount );

    return true;
  }

  return false;
}


void Sapphire::Scripting::ScriptMgr::onInstanceStateChange( const World::Notifications::InstanceStateChanged& event )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::InstanceContentScript >( instanceScriptId( event.instance ) );
  if( script )
    script->onStateChange( event.instance, event.previousState, event.state );
}


bool Sapphire::Scripting::ScriptMgr::onInstanceEnterTerritory( InstanceContent& instance, Entity::Player& player,
                                                               uint32_t eventId, uint16_t param1, uint16_t param2 )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::InstanceContentScript >( instanceScriptId( instance ) );
  if( script )
  {
    script->onEnterTerritory( instance, player, eventId, param1, param2 );
    return true;
  }

  return false;
}

void Sapphire::Scripting::ScriptMgr::onInstancePlayerRemoved( const World::Notifications::InstancePlayerRemoved& event )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::InstanceContentScript >( instanceScriptId( event.instance ) );
  if( script )
    script->onLeaveTerritory( event.instance, event.player );
}

void Sapphire::Scripting::ScriptMgr::onInstanceDirectorSequenceUpdated( const World::Notifications::InstanceDirectorSequenceUpdated& event )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::InstanceContentScript >( instanceScriptId( event.instance ) );
  if( script )
    script->onDirectorSeqChange( event.instance, event.sequence );
}

void Sapphire::Scripting::ScriptMgr::onInstanceDirectorFlagsUpdated( const World::Notifications::InstanceDirectorFlagsUpdated& event )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::InstanceContentScript >( instanceScriptId( event.instance ) );
  if( script )
    script->onDirectorFlagChange( event.instance, event.flags );
}

void Sapphire::Scripting::ScriptMgr::onInstanceDirectorVarUpdated( const World::Notifications::InstanceDirectorVarUpdated& event )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::InstanceContentScript >( instanceScriptId( event.instance ) );
  if( script )
    script->onDirectorVarChange( event.instance, event.index, event.value );
}

void Sapphire::Scripting::ScriptMgr::onInstanceCustomVarUpdated( const World::Notifications::InstanceCustomVarUpdated& event )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::InstanceContentScript >( instanceScriptId( event.instance ) );
  if( script )
    script->onCustomVarChange( event.instance, event.index, event.value );
}

void Sapphire::Scripting::ScriptMgr::onInstanceActorDeath( const World::Notifications::InstanceActorDied& event )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::InstanceContentScript >( instanceScriptId( event.instance ) );
  if( script )
    script->onActorDeath( event.instance, event.actor );
}

bool Sapphire::Scripting::ScriptMgr::onPlayerSetup( QuestBattle& instance, Entity::Player& player )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::QuestBattleScript >( instance.getDirectorId() );
  if( script )
  {
    script->onPlayerSetup( instance, player );
    return true;
  }

  return false;
}

bool Sapphire::Scripting::ScriptMgr::onInstanceInit( QuestBattle& instance )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::QuestBattleScript >( instance.getDirectorId() );
  if( script )
  {
    script->onInit( instance );
    return true;
  }

  return false;
}

bool Sapphire::Scripting::ScriptMgr::onInstanceUpdate( QuestBattle& instance, uint64_t tickCount )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::QuestBattleScript >( instance.getDirectorId() );

  if( script )
  {
    script->onUpdate( instance, tickCount );
    return true;
  }

  return false;
}

bool Sapphire::Scripting::ScriptMgr::onDutyCommence( QuestBattle& instance, Entity::Player& player )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::QuestBattleScript >( instance.getDirectorId() );

  if( script )
  {
    script->onDutyCommence( instance, player );
    return true;
  }

  return false;
}

bool Sapphire::Scripting::ScriptMgr::onInstanceEnterTerritory( QuestBattle& instance, Entity::Player& player,
                                                               uint32_t eventId, uint16_t param1, uint16_t param2 )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::QuestBattleScript >( instance.getDirectorId() );
  if( script )
  {
    script->onEnterTerritory( instance, player, eventId, param1, param2 );
    return true;
  }

  return false;
}

Sapphire::Scripting::NativeScriptMgr& Sapphire::Scripting::ScriptMgr::getNativeScriptHandler()
{
  return *m_nativeScriptMgr;
}

bool
Sapphire::Scripting::ScriptMgr::onDutyComplete( QuestBattle& instance, Sapphire::Entity::Player& player )
{
  auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::QuestBattleScript >( instance.getDirectorId() );
  if( script )
  {
    auto questIdx = player.getQuestIndex( instance.getQuestId() );
    if( questIdx < 0 )
      return false;
    auto& quest = player.getQuestByIndex( questIdx );
    const auto preQ = quest;
    script->onDutyComplete( instance, player );
    if( quest != preQ )
      player.updateQuest( quest );

    return true;
  }

  return false;
}

bool Sapphire::Scripting::ScriptMgr::onSay( Sapphire::Entity::Player& player, uint64_t actorId, uint32_t eventId,
                                            uint32_t sayId )
{
  auto eventType = static_cast< uint16_t >( eventId >> 16 );
  auto& exdData = Common::Service< Data::ExdData >::ref();
  if( eventType == Event::EventHandler::EventHandlerType::Quest )
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::QuestScript >( eventId );
    if( !script )
    {
      auto questInfo = exdData.getRow< Excel::Quest >( eventId );
      if( questInfo )
      {
        World::Manager::PlayerMgr::sendUrgent( player, "Quest not implemented: {0} ({1})",
                                               questInfo->getString( questInfo->data().Text.Name ), eventId );
        return false;
      }
    }

    auto& pEventMgr = Common::Service< World::Manager::EventMgr >::ref();
    auto actor = pEventMgr.getActorBaseId( static_cast< uint32_t >( actorId ) );

    auto questId = static_cast< uint16_t >( eventId );
    if( player.hasQuest( eventId ) )
    {
      World::Quest preQ;
      auto questIdx = player.getQuestIndex( questId );
      auto& quest = player.getQuestByIndex( questIdx );
      preQ = quest;
      script->onSay( quest, player, actor, sayId );
      if( quest != preQ )
        player.updateQuest( quest );
    }
    else
    {
      auto newQuest = World::Quest( questId, 0, 0 );
      script->onSay( newQuest, player, actor, sayId );
    }
    return true;
  }
  return false;
}

bool Sapphire::Scripting::ScriptMgr::onEnterMapRange( Territory& teri, Entity::Player& player, const MapRangeEntry& mapRange )
{
  if( auto pInstance = teri.getAsInstanceContent() )
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::InstanceContentScript >( instanceScriptId( *pInstance ) );
    if( script )
    {
      script->onEnterMapRange( *pInstance, player, mapRange );
      return true;
    }
  }
  else if( auto pQuestBattle = teri.getAsQuestBattle() )
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::QuestBattleScript >( pQuestBattle->getDirectorId() );
    if( script )
    {
      script->onEnterMapRange( *pQuestBattle, player, mapRange );
      return true;
    }
  }
  else
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::ZoneScript >( teri.getTerritoryTypeId() );
    if( script )
    {
      script->onEnterMapRange( teri, player, mapRange );
      return true;
    }
  }
  return false;
}

bool Sapphire::Scripting::ScriptMgr::onExitMapRange( Territory& teri, Entity::Player& player, const MapRangeEntry& mapRange )
{
  if( auto pInstance = teri.getAsInstanceContent() )
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::InstanceContentScript >( instanceScriptId( *pInstance ) );
    if( script )
    {
      script->onExitMapRange( *pInstance, player, mapRange );
      return true;
    }
  }
  else if( auto pQuestBattle = teri.getAsQuestBattle() )
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::QuestBattleScript >( pQuestBattle->getDirectorId() );
    if( script )
    {
      script->onExitMapRange( *pQuestBattle, player, mapRange );
      return true;
    }
  }
  else
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::ZoneScript >( teri.getTerritoryTypeId() );
    if( script )
    {
      script->onExitMapRange( teri, player, mapRange );
      return true;
    }
  }
  return false;
}

bool Sapphire::Scripting::ScriptMgr::onEnterEventRange( Territory& teri, Entity::Player& player, const InstanceObjectCache::GimmickRect& gimmickRect )
{
  if( auto pInstance = teri.getAsInstanceContent() )
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::InstanceContentScript >( instanceScriptId( *pInstance ) );
    if( script )
    {
      script->onEnterEventRange( *pInstance, player, gimmickRect );
      return true;
    }
  }
  else if( auto pQuestBattle = teri.getAsQuestBattle() )
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::QuestBattleScript >( pQuestBattle->getDirectorId() );
    if( script )
    {
      script->onEnterEventRange( *pQuestBattle, player, gimmickRect );
      return true;
    }
  }
  else
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::ZoneScript >( teri.getTerritoryTypeId() );
    if( script )
    {
      script->onEnterEventRange( teri, player, gimmickRect );
      return true;
    }
  }
  return false;
}

bool Sapphire::Scripting::ScriptMgr::onExitEventRange( Territory& teri, Entity::Player& player, const InstanceObjectCache::GimmickRect& gimmickRect )
{
  if( auto pInstance = teri.getAsInstanceContent() )
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::InstanceContentScript >( instanceScriptId( *pInstance ) );
    if( script )
    {
      script->onExitEventRange( *pInstance, player, gimmickRect );
      return true;
    }
  }
  else if( auto pQuestBattle = teri.getAsQuestBattle() )
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::QuestBattleScript >( pQuestBattle->getDirectorId() );
    if( script )
    {
      script->onExitEventRange( *pQuestBattle, player, gimmickRect );
      return true;
    }
  }
  else
  {
    auto script = m_nativeScriptMgr->getScript< Sapphire::ScriptAPI::ZoneScript >( teri.getTerritoryTypeId() );
    if( script )
    {
      script->onExitEventRange( teri, player, gimmickRect );
      return true;
    }
  }
  return false;
}
