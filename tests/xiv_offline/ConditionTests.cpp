#include "TestSuites.h"

#include <Actor/Player.h>
#include <Actor/BNpc.h>
#include <Logging/Logger.h>
#include <Service.h>
#include <Util/Util.h>
#include <Action/Action.h>
#include <Event/EventDefs.h>
#include <Event/SceneFlags.h>
#include <Manager/EventMgr.h>
#include <Network/PacketWrappers/ConditionPacket.h>

using namespace Sapphire;
using namespace Sapphire::World;
using namespace Sapphire::Network::Packets::WorldPackets::Server;

namespace Sapphire::World::Tests
{
  bool testPlayerConditions( Entity::Player& player )
  {
    using Flag = Common::PlayerCondition;
    using Handler = Event::EventHandler;
    auto& events = Common::Service< Manager::EventMgr >::ref();
    const auto initial = player.getConditions();
    if( initial[ 2 ] != 0x02 || player.isInCombat() )
      return false;
    player.setConditions( { Flag::Unconscious, Flag::Jumping, Flag::Mounting, Flag::Count, static_cast< Flag >( 255 ) } );
    if( initial != player.getConditions() )
      return false;
    player.setConditions( { Flag::InCombat, Flag::Casting, Flag::BoundByDuty, Flag::BetweenAreas } );
    player.setCondition( Flag::InCombat );
    ConditionPacket packet( player );
    const auto& data = packet.data();
    if( data.conditionFlags[ 2 ] != 0x0c || data.conditionFlags[ 3 ] != 0x04 ||
        data.conditionFlags[ 4 ] != 0x20 || data.__padding1 )
      return false;
    player.removeCondition( Flag::InCombat );
    player.removeCondition( Flag::BetweenAreas );
    if( !player.hasCondition( Flag::OutOfCombat ) || player.isInCombat() )
      return false;

    constexpr uint32_t required = FADE_OUT | NO_DEFAULT_CAMERA | CONDITION_CUTSCENE | HIDE_UI | HIDE_HOTBAR |
                                  INVIS_OTHER_PC | INVIS_PARTY_PC | INVIS_ALLIANCE_PC | INVIS_COMPANION |
                                  INVIS_PARTY_BUDDY | INVIS_ALLIANCE_BUDDY;
    constexpr uint32_t keep = DISABLE_SKIP | INVIS_ENPC | SILENT_ENTER_TERRI_BGM;
    const auto camera = [=]( uint32_t handler, uint16_t scene ) {
      auto flags = Event::sceneFlags( handler, scene, keep );
      return ( flags & ( required | keep ) ) == ( required | keep ) &&
             Event::sceneFlags( handler, scene, flags ) == flags;
    };
    const auto exact = []( uint32_t handler, uint16_t scene, uint32_t requested, uint32_t expected ) {
      return Event::sceneFlags( handler, scene, requested ) == expected &&
             Event::sceneFlags( handler, scene, expected ) == expected;
    };
    constexpr uint32_t extra = keep | LOCK_HUD;
    if( !camera( 66408, 5 ) || !camera( 65730, 3 ) ||
        !camera( 721219, 2 ) || !camera( 720916, 100 ) ||
        !camera( 0x80060010, 7 ) || !camera( 0x80060036, 7 ) ||
        !camera( 0x20009, 1000 ) || Event::sceneFlags( 67153, 10, 0 ) != 0xF8402EFBu )
      return false;
    if( !exact( 65792, 18, HIDE_HOTBAR | CONDITION_CUTSCENE, required & ~FADE_OUT ) ||
        !exact( 65792, 18, FADE_OUT | extra, required | extra ) ||
        !exact( 65792, 17, HIDE_HOTBAR, HIDE_HOTBAR ) ||
        !exact( 65983, 21, HIDE_HOTBAR, required & ~FADE_OUT ) ||
        !exact( 65983, 21, FADE_OUT | extra, required | extra ) ||
        !exact( 65983, 20, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI, required ) ||
        !exact( 65983, 22, HIDE_HOTBAR, HIDE_HOTBAR ) ||
        !exact( 66086, 6, FADE_OUT | HIDE_HOTBAR | CONDITION_CUTSCENE | HIDE_UI, required | INVIS_ENPC ) ||
        !exact( 66086, 5, NONE, required ) || !exact( 66086, 7, NONE, HIDE_HOTBAR ) )
      return false;
    constexpr uint32_t instanceMask = 0x08502403;
    constexpr uint32_t questMask = 0x00402c02;
    constexpr uint32_t cityMask = 0x004bac05;
    constexpr uint32_t customTalkMask = 0xf8482ef1;
    for( auto handler : { 0x80030002u, 0x80030003u, 0x80030004u, 0x80030025u, 0x80034E21u } )
      if( !exact( handler, 1, 0x0753A401, 0x0853A401 ) || !exact( handler, 2, 0x2001, 0x2001 ) )
        return false;
    if( !exact( 0x80032716, 1, 0x0753A401, 0x08502401 ) ||
        !exact( 0x80030006, 1, 0x0753A401, 0x0853A401 ) ||
        !exact( 0x80030006, 3, 0, instanceMask ) ||
        !exact( 0x80030006, 1, LOCK_HUD, LOCK_HUD ) ||
        !exact( 0x80030002, 3, instanceMask, instanceMask ) ||
        !exact( 0x80030025, 3, CONDITION_CUTSCENE, instanceMask ) ||
        !exact( 0x80030004, 3, instanceMask, instanceMask ) ||
        !exact( 0x80030004, 3, extra, extra | instanceMask ) ||
        !exact( 65575, 4, FADE_OUT | HIDE_HOTBAR | CONDITION_CUTSCENE | HIDE_UI, questMask ) ||
        !exact( 65575, 4, extra, extra | questMask ) ||
        !exact( 0x130002, 0, cityMask, cityMask ) ||
        !exact( 0x130002, 0, extra, extra | cityMask ) ||
        !exact( 0xb0094, 3, customTalkMask, customTalkMask ) ||
        !exact( 0xb0094, 3, extra, extra | customTalkMask ) )
      return false;
    constexpr uint32_t ordinary = HIDE_HOTBAR | NO_DEFAULT_CAMERA;
    if( Event::sceneFlags( 66408, 4, HIDE_HOTBAR ) != HIDE_HOTBAR ||
        Event::sceneFlags( 66408, 6, NONE ) != HIDE_HOTBAR ||
        Event::sceneFlags( 720906, 0, ordinary ) != ordinary ||
        Event::sceneFlags( 0x130002, 1, ordinary ) != ordinary ||
        Event::sceneFlags( 0x80030004, 1, ordinary ) != ordinary ||
        Event::sceneFlags( 0x80060010, 60000, 0x40000 ) != 0x40000 ||
        Event::sceneFlags( 0x80060010, 60001, 0x40000 ) != 0x40000 ||
        !exact( 0x90001, 5, NONE, HIDE_HOTBAR ) ||
        !exact( 0xB0001, 0, DISABLE_SKIP, DISABLE_SKIP | HIDE_HOTBAR ) ||
        !exact( 0x40001, 0, NONE, ordinary ) ||
        !exact( 0x50001, 0, NONE, ordinary ) ||
        !exact( 0xA0001, 0, NONE, NONE ) ||
        !exact( 0x30001, 0, NONE, NONE ) )
      return false;

    // The movie condition overlays the event lock. On return a player
    // still belongs to the duty but must be able to move and claim loot.
    for( auto director : { 0x80030004u, 0x80060010u } )
    {
      for( auto type : { Handler::EnterTerritory, Handler::GameProgress } )
      {
        events.eventStart( player, player.getId(), director, type, 1, 1 );
        if( !player.hasCondition( Flag::TerritoryEvent ) || player.hasCondition( Flag::InNpcEvent ) )
          return false;
        events.playScene( player, director, 3, CONDITION_CUTSCENE );
        if( !player.hasCondition( Flag::TerritoryEvent ) || !player.hasCondition( Flag::OccupiedInCutscene ) )
          return false;
        events.handleReturnEventScene( player, director, 3, 0, 0, {} );
        if( player.isOccupiedByEvent() || !player.hasCondition( Flag::BoundByDuty ) )
          return false;
      }
    }

    constexpr uint32_t opening = 0x130002;
    events.eventStart( player, player.getId(), opening, Handler::EnterTerritory, 0, 183 );
    events.playScene( player, opening, 0, NONE );
    if( !player.hasCondition( Flag::InQuestEvent ) || player.hasCondition( Flag::InNpcEvent ) ||
        !player.hasCondition( Flag::OccupiedInCutscene ) )
      return false;
    events.playScene( player, opening, 1, NONE );
    if( !player.hasCondition( Flag::InQuestEvent ) || player.isInCutscene() )
      return false;
    events.handleReturnEventScene( player, opening, 1, 0, 0, {} );
    events.eventStart( player, player.getId(), 65575, Handler::Talk, 0, 0 );
    events.playQuestScene( player, 65575, 2, NONE, [ &events, opening ]( Quest&, Entity::Player& actor, const Event::SceneResult& ) {
      events.eventStart( actor, actor.getId(), opening, Handler::Nest, 0, 0 );
      events.playScene( actor, opening, 30, NONE, { 2 } );
    } );
    events.handleReturnEventScene( player, 65575, 2, 0, 0, {} );
    if( player.getEventCount() != 2 || !player.hasCondition( Flag::InQuestEvent ) || player.isInCutscene() )
      return false;
    events.handleReturnEventScene( player, opening, 30, 0, 0, {} );
    if( player.getEventCount() || player.isOccupiedByEvent() || !player.hasCondition( Flag::BoundByDuty ) )
      return false;
    Logger::info( "Director locks and Gridania opening, dialogue and nested release passed" );

    constexpr uint32_t spawnQuest = 0x1070A;
    for( bool preexisting : { false, true } )
    {
      if( preexisting )
        player.setCondition( Flag::Mounting56 );
      events.eventStart( player, player.getId(), spawnQuest, Handler::WithinRange, 0, 0 );
      player.refreshEventConditions();
      if( player.isOccupiedByEvent() )
        return false;
      events.playQuestScene( player, spawnQuest, 6, NO_DEFAULT_CAMERA );
      if( player.isOccupiedByEvent() || !player.hasCondition( Flag::Mounting56 ) )
        return false;
      events.eventStart( player, player.getId(), 0xB0001, Handler::Nest, 0, 0 );
      events.playScene( player, 0xB0001, 0, NONE );
      if( !player.hasCondition( Flag::InQuestEvent ) || !player.hasCondition( Flag::Mounting56 ) )
        return false;
      events.handleReturnEventScene( player, 0xB0001, 0, 0, 0, {} );
      if( player.isOccupiedByEvent() || !player.hasCondition( Flag::Mounting56 ) )
        return false;
      events.handleReturnEventScene( player, spawnQuest, 6, 0, 0, {} );
      if( player.getEventCount() || player.hasCondition( Flag::Mounting56 ) != preexisting )
        return false;
      player.removeCondition( Flag::Mounting56 );
    }
    events.eventStart( player, player.getId(), spawnQuest, Handler::WithinRange, 0, 0 );
    events.playQuestScene( player, spawnQuest, 17, NONE );
    player.setConditions( { Flag::Mounting56 } );
    events.handleReturnEventScene( player, spawnQuest, 17, 0, 0, {} );
    if( !player.hasCondition( Flag::Mounting56 ) )
      return false;
    player.removeCondition( Flag::Mounting56 );
    // ScenarioMessage has the same 0x2001 mask but requires the quest lock.
    events.eventStart( player, player.getId(), 0x10438, Handler::WithinRange, 0, 0 );
    events.playQuestScene( player, 0x10438, 2, NO_DEFAULT_CAMERA );
    if( !player.hasCondition( Flag::InQuestEvent ) || player.hasCondition( Flag::Mounting56 ) )
      return false;
    events.handleReturnEventScene( player, 0x10438, 2, 0, 0, {} );
    events.eventStart( player, player.getId(), spawnQuest, Handler::Talk, 0, 0 );
    events.playQuestScene( player, spawnQuest, 6, NO_DEFAULT_CAMERA );
    if( !player.hasCondition( Flag::InQuestEvent ) || player.hasCondition( Flag::Mounting56 ) )
      return false;
    events.handleReturnEventScene( player, spawnQuest, 6, 0, 0, {} );
    if( player.isOccupiedByEvent() || !player.hasCondition( Flag::Casting ) )
      return false;
    Logger::info( "Range notification, scenario message, talk and condition ownership passed" );

    // You Can't Take It with You moves from a trade into a two-shot and
    // back to a normal interaction. A late return must not undo the camera.
    constexpr uint32_t story = 66408;
    events.eventStart( player, player.getId(), story, Handler::Talk, 0, 0 );
    events.playQuestScene( player, story, 4, HIDE_HOTBAR );
    if( player.isInCutscene() )
      return false;
    events.playQuestScene( player, story, 5, HIDE_HOTBAR );
    events.handleReturnEventScene( player, story, 4, 0, 0, {} );
    if( !player.isInCutscene() || !player.hasCondition( Flag::OccupiedInCutscene ) )
      return false;
    events.playQuestScene( player, story, 6, HIDE_HOTBAR );
    if( player.isInCutscene() || player.hasCondition( Flag::OccupiedInCutscene ) )
      return false;
    events.eventFinish( player, story, 1 );
    Logger::info( "Scene camera flags, shared helpers, ordinary prompts and cutscene cleanup passed" );

    constexpr uint32_t talk = 0x90001;
    constexpr uint32_t nested = 0xb0001;
    constexpr uint32_t quest = 0x10001;
    events.eventStart( player, player.getId(), talk, Handler::Talk, 0, 0 );
    events.playScene( player, talk, 1, CONDITION_CUTSCENE );
    if( !player.hasCondition( Flag::InNpcEvent ) || !player.hasCondition( Flag::OccupiedInCutscene ) ||
        player.hasCondition( Flag::WatchingCutscene ) || !player.isInCutscene() )
      return false;
    events.eventStart( player, player.getId(), nested, Handler::Nest, 0, 0 );
    events.playScene( player, nested, 2, 0 );
    events.eventFinish( player, nested, 1 );
    if( !player.isInCutscene() || !player.hasCondition( Flag::Casting ) || player.getEventCount() != 1 )
      return false;
    events.eventStart( player, player.getId(), nested, Handler::Nest, 0, 0,
                       [ &events, nested ]( Entity::Player& actor, uint64_t ) {
                         events.eventStart( actor, actor.getId(), nested, Handler::Nest, 0, 0 );
                         events.playScene( actor, nested, 4, CONDITION_CUTSCENE );
                       } );
    events.eventFinish( player, nested, 1 );
    if( !player.getEvent( nested ) || !player.getEvent( nested )->isCutscene() )
      return false;
    events.eventFinish( player, nested, 1 );
    events.playScene( player, talk, 3, 0 );
    if( player.isInCutscene() || !player.isOccupiedByEvent() )
      return false;
    events.handleReturnEventScene( player, talk, 2, 0, 0, {} );
    if( !player.getEvent( talk ) || !player.getEvent( talk )->acceptsReturn( 3 ) || !player.isOccupiedByEvent() )
      return false;
    events.handleReturnEventScene( player, talk, 3, 0, 0, {} );
    if( player.isOccupiedByEvent() || !player.hasCondition( Flag::Casting ) || !player.hasCondition( Flag::BoundByDuty ) )
      return false;
    player.removeCondition( Flag::Casting );
    player.removeCondition( Flag::BoundByDuty );

    // Both cutscene variants can outlive an ordinary server event.
    for( auto flag : { Flag::WatchingCutscene, Flag::WatchingCutscene70 } )
    {
      player.setCondition( flag );
      events.eventStart( player, player.getId(), talk, Handler::Talk, 0, 0 );
      events.playScene( player, talk, 5, CONDITION_CUTSCENE );
      events.handleReturnIntAndStringEventScene( player, talk, 5, "", 0 );
      if( !player.isInCutscene() || player.hasCondition( Flag::OccupiedInCutscene ) || player.getEventCount() )
        return false;
      player.removeCondition( flag );
    }

    events.eventStart( player, player.getId(), quest, Handler::EnterTerritory, 0, 0 );
    if( !player.hasCondition( Flag::TerritoryEvent ) )
      return false;
    events.eventFinish( player, quest, 1 );
    events.eventStart( player, player.getId(), quest, Handler::Talk, 0, 0 );
    if( !player.hasCondition( Flag::InQuestEvent ) )
      return false;
    events.eventStart( player, player.getId(), talk, Handler::Talk, 0, 0 );
    events.playScene( player, talk, 1, 0 );
    events.handleReturnStringEventScene( player, talk, 1, "" );
    if( !player.hasCondition( Flag::InQuestEvent ) || player.hasCondition( Flag::InNpcEvent ) )
      return false;
    events.eventFinish( player, quest, 1 );

    for( bool interrupt : { false, true } )
    {
      events.eventStart( player, player.getId(), talk, Handler::Talk, 0, 0 );
      events.eventActionStart( player, talk, 1, nullptr, nullptr, 0 );
      auto pAction = player.getCurrentAction();
      if( !pAction || player.getConditions()[ 2 ] != 0x42 || player.hasCondition( Flag::Casting ) )
        return false;
      if( interrupt )
        pAction->interrupt();
      else
        pAction->execute();
      player.setCurrentAction( nullptr );
      if( player.getEventCount() || player.getConditions() != initial )
        return false;
    }
    Logger::info( "3.3 condition packet, nested scenes, quest occupation and event actions passed" );
    return true;
  }
}// namespace Sapphire::World::Tests
