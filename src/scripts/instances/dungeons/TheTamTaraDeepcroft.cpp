#include <ScriptObject.h>
#include <Territory/InstanceContent.h>
#include <Territory/Dungeon.h>
#include <Actor/EventObject.h>
#include <Actor/Player.h>
#include <Actor/BNpc.h>
#include <Encounter/Encounter.h>
#include <Network/Util/PacketUtil.h>

using namespace Sapphire;

class TheTamTaraDeepcroft : public Sapphire::ScriptAPI::InstanceContentScript
{
  enum Objective : uint8_t { Remaining, Rosary, Barrier, OrbCount, Checkpoints };
  enum LocalState : uint32_t { IntroPlayed, EndingPlayed, LastSoulcounter };

  void playScene( InstanceContent& instance, LocalState key, std::vector< uint32_t > args )
  {
    const uint64_t bit = 1ull << key;
    for( const auto& [ id, player ] : instance.getPlayers() )
    {
      auto played = instance.getCustomVar( id );
      if( ( played & bit ) || !player->isLoadingComplete() || player->getEventCount() ||
          player->hasCondition( Common::PlayerCondition::WatchingCutscene ) )
        continue;
      instance.setCustomVar( id, played | bit );
      eventMgr().eventStart( *player, player->getId(), instance.getDirectorId(), Event::EventHandler::GameProgress, 1, 1 );
      eventMgr().playScene( *player, instance.getDirectorId(), 3, 0x08502403, args );
    }
  }

public:
  TheTamTaraDeepcroft() : Sapphire::ScriptAPI::InstanceContentScript( 2 )
  { }

  void onInit( InstanceContent& instance ) override
  {
    Entity::EventObjectPtr pEObj;

    pEObj = instance.addEObj( "Cultistorb", 2000061, 3816929, 1958519, 4, { -8.115554f, 31.427530f, -15.950320f }, 1.000000f, 1.570316f, 0 );
    // States -> vf_beam1_on (id: 10) vf_beam1_off (id: 11) all_off (id: 22) 

    pEObj = instance.addEObj( "Cultistorb_1", 2000062, 3817025, 1958523, 4, { -22.784361f, 25.526300f, 20.482220f }, 1.000000f, 0.625768f, 0 );
    // States -> vf_beam2_off (id: 5) vf_beam2_on (id: 6) all_off (id: 16) 

    pEObj = instance.addEObj( "Exit", 2000139, 0, 1958526, 4, { -42.771080f, 14.067750f, -17.288521f }, 0.991789f, 0.000144f, 0 ); 

    pEObj = instance.addEObj( "Sealedbarrier", 2000060, 2065984, 1958528, 4, { -103.196800f, 16.825590f, 15.152160f }, 0.950000f, 2.097429f, 0 );

    pEObj = instance.addEObj( "Cultistrosary", 2000057, 0, 1958529, 4, { -179.952606f, 14.711600f, -4.996500f }, 0.750000f, -1.570796f, 0 ); 

    pEObj = instance.addEObj( "Cultistorb_2", 2000063, 3817039, 1958530, 4, { -89.733833f, 15.701490f, 13.923830f }, 0.991789f, -0.925086f, 0 );
    // States -> vf_beam3_off (id: 6) vf_beam3_on (id: 7) all_off (id: 17) 

    pEObj = instance.addEObj( "Cultistorb_3", 2000067, 3817052, 1958536, 4, { -94.766899f, 15.709600f, 3.820237f }, 1.000000f, -1.227375f, 0 );
    // States -> vf_beam3_off (id: 6) vf_beam3_on (id: 7) all_off (id: 17) 

    pEObj = instance.addEObj( "unknown_0", 2000054, 0, 1968438, 4, { -53.345570f, 49.647820f, -146.799103f }, 0.991760f, 0.000048f, 0 ); 

    pEObj = instance.addEObj( "sgvf_w_lvd_b0118_5", 2001741, 3860684, 3689242, 4, { -64.365189f, 15.049010f, -4.720837f }, 1.000000f, 0.000000f, 0 ); 
    // States -> vf_bextwall_on (id: 3) vf_bextwall_of (id: 4) 
    pEObj->addCollisionBox( { -64.365189, 17.549011, -4.720837 }, -0.000000, 7.500000, 4.000000, 0.750000 );

    pEObj = instance.addEObj( "unknown_1", 2001085, 0, 3861129, 4, { -68.771881f, 15.144450f, -3.840616f }, 0.539465f, -1.095357f, 0 );

    pEObj = instance.addEObj( "Shortcut", 2000700, 0, 4108030, 4, { -57.755428f, 47.653931f, -120.622597f }, 0.991760f, 0.000048f, 0 ); 

    pEObj = instance.addEObj( "sgvf_w_lvd_b0118", 2001697, 4108043, 4108044, 4, { 13.157160f, 29.280100f, -7.370761f }, 1.000000f, 0.000000f, 0 ); 
    // States -> vf_bextwall_on (id: 3) vf_bextwall_of (id: 4) 
    pEObj->addCollisionBox( { 13.157160, 31.780100, -7.370761 }, -0.000000, 7.500000, 4.000000, 0.750000 );

    pEObj = instance.addEObj( "sgvf_w_lvd_b0118_1", 2001698, 4108046, 4108049, 4, { -18.524361f, 23.342850f, 42.375740f }, 1.000000f, 0.000000f, 0 ); 
    // States -> vf_bextwall_on (id: 3) vf_bextwall_of (id: 4) 
    pEObj->addCollisionBox( { -18.524361, 25.842850, 42.375740 }, -0.000000, 7.500000, 4.000000, 0.750000 );

    pEObj = instance.addEObj( "sgvf_w_lvd_b0118_2", 2001699, 4108055, 4108060, 4, { 19.811380f, 30.119770f, -20.717630f }, 1.000000f, 0.000000f, 0 ); 
    // States -> vf_bextwall_on (id: 3) vf_bextwall_of (id: 4) 
    pEObj->addCollisionBox( { 19.811380, 32.619770, -20.717630 }, -0.000000, 7.500000, 4.000000, 0.750000 );

    pEObj = instance.addEObj( "unknown_2", 2001700, 0, 4108066, 4, { 19.739401f, 30.119801f, -19.838511f }, 1.000000f, -1.409440f, 0 );

    pEObj = instance.addEObj( "sgvf_w_lvd_b0118_3", 2001701, 4108071, 4108072, 4, { -3.087158f, 23.754129f, 40.895020f }, 1.000000f, 0.000000f, 0 ); 
    // States -> vf_bextwall_on (id: 3) vf_bextwall_of (id: 4) 
    pEObj->addCollisionBox( { -3.087158, 26.254129, 40.895020 }, -0.000000, 7.500000, 4.000000, 0.750000 );

    pEObj = instance.addEObj( "unknown_3", 2001702, 0, 4108073, 4, { -3.984208f, 23.754129f, 41.874859f }, 1.000000f, 0.674951f, 0 );

    pEObj = instance.addEObj( "sgvf_w_lvd_b0118_4", 2001703, 4108078, 4108097, 4, { -95.779678f, 14.524550f, 45.017761f }, 1.000000f, 0.000000f, 0 ); 
    // States -> vf_bextwall_on (id: 3) vf_bextwall_of (id: 4) 
    pEObj->addCollisionBox( { -95.779678, 17.024551, 45.017761 }, -0.000000, 7.500000, 4.000000, 0.750000 );

    pEObj = instance.addEObj( "unknown_4", 2001704, 0, 4108099, 4, { -97.035683f, 14.524550f, 44.317101f }, 1.000000f, -0.656351f, 0 );

    pEObj = instance.addEObj( "Entrance", 2000182, 4108136, 4108138, 5, { -57.606178f, 49.507038f, -142.170105f }, 1.000000f, 0.000000f, 0 ); 
    // States -> vf_lock_on (id: 11) vf_lock_of (id: 12) 
    pEObj->addCollisionBox( { -57.606178, 51.507038, -145.170105 }, -0.000000, 1.300000, 4.000000, 0.250000 );
    pEObj->addCollisionBox( { -57.596375, 51.507038, -139.170105 }, -0.000000, 1.300000, 4.000000, 0.250000 );
    pEObj->addCollisionBox( { -54.606178, 51.507038, -142.166214 }, -1.570451, 1.300000, 4.000000, 0.250000 );
    pEObj->addCollisionBox( { -60.606178, 51.507038, -142.159134 }, -1.570451, 1.300000, 4.000000, 0.250000 );
    pEObj->addCollisionBox( { -59.706177, 51.507038, -144.270111 }, -0.785398, 1.400000, 4.000000, 0.250000 );
    pEObj->addCollisionBox( { -55.506180, 51.507038, -140.070099 }, -0.785398, 1.400000, 4.000000, 0.250000 );
    pEObj->addCollisionBox( { -55.506180, 51.507038, -144.270111 }, 0.785398, 1.400000, 4.000000, 0.250000 );
    pEObj->addCollisionBox( { -59.706177, 51.507038, -140.070099 }, 0.785398, 1.400000, 4.000000, 0.250000 );

    // CreateObject distinguishes invisible arena boundaries from usable
    // objectives. Both use all three visibility bits when removed.
    for( const auto* name : { "Cultistorb", "Cultistorb_1", "Cultistorb_2", "Cultistorb_3", "Sealedbarrier",
                              "Cultistrosary", "Shortcut", "Exit" } )
      instance.getEObjByName( name )->setHideMask( 7 );
    for( const auto* name : { "Entrance", "sgvf_w_lvd_b0118", "sgvf_w_lvd_b0118_1", "sgvf_w_lvd_b0118_2",
                              "sgvf_w_lvd_b0118_3", "sgvf_w_lvd_b0118_4", "sgvf_w_lvd_b0118_5",
                              "unknown_1", "unknown_2", "unknown_3", "unknown_4" } )
    {
      auto object = instance.getEObjByName( name );
      object->setSpawnFlag( 1 );
      object->setHideMask( 7 );
    }
    for( const auto* name : { "sgvf_w_lvd_b0118_2", "sgvf_w_lvd_b0118_3", "sgvf_w_lvd_b0118_4", "sgvf_w_lvd_b0118_5" } )
    {
      auto wall = instance.getEObjByName( name );
      wall->setHidden( true );
      wall->setCollisionEnabled( false );
    }

    instance.setDirectorVar( Remaining, 0x3e );
    instance.registerEncounterDefinition( World::Encounter::EncounterDefinition::load( "dungeons/tamtara/Deepcroft" ),
                                          instance.getAsInstanceContent() )->init();
    instance.getDungeon().load( "tamtara" );
  }

  void onUpdate( InstanceContent& instance, uint64_t tickCount ) override
  {
    if( instance.getState() == InstanceContentState::DutyFinished )
    {
      auto boundary = instance.getEObjByName( "unknown_1" );
      if( !boundary->getPermissionInvisibility() )
        boundary->setHidden( true );
      playScene( instance, EndingPlayed, { 27, 1, 18, 0 } );
      return;
    }
    if( instance.getState() != InstanceContentState::DutyInProgress )
      return;
    instance.getEncounter( "Deepcroft" )->update( tickCount );
    if( instance.getDirectorVar( OrbCount ) == 4 )
      playScene( instance, IntroPlayed, { 26, 1, 38, 1 } );

    struct Ritual { const char* key; const char* boundary; uint32_t soulcounter; };
    static constexpr Ritual rituals[] = {
      { "RitualOne", "unknown_2", 3859972 }, { "RitualTwo", "unknown_3", 3859980 }, { "RitualThree", "unknown_4", 3859984 }
    };
    bool fighting = false;
    for( const auto& ritual : rituals )
    {
      auto fight = instance.getEncounter( ritual.key );
      auto boundary = instance.getEObjByName( ritual.boundary );
      if( fight->getStatus() == World::Encounter::EncounterStatus::SUCCESS && !boundary->getPermissionInvisibility() )
      {
        boundary->setHidden( true );
        if( !instance.getPlayers().empty() )
          instance.sendEventLogMessage( *instance.getPlayers().begin()->second, instance, 2006 );
      }
      if( fight->getStatus() != World::Encounter::EncounterStatus::ACTIVE )
        continue;
      fighting = true;
      auto soulcounter = fight->getBNpc( ritual.soulcounter );
      if( soulcounter && soulcounter->getId() != instance.getCustomVar( LastSoulcounter ) && !instance.getPlayers().empty() )
      {
        instance.setCustomVar( LastSoulcounter, soulcounter->getId() );
        instance.sendEventLogMessage( *instance.getPlayers().begin()->second, instance, 2009, { 455, 1 } );
      }
    }
    if( !fighting && instance.getCurrentBGM() == 37 )
      instance.setCurrentBGM( 0 );
  }

  void onTalk( InstanceContent& instance, Entity::Player& player, Entity::EventObject& eobj, uint32_t eventId ) override
  {
    const auto& name = eobj.getName();
    if( name != "Sealedbarrier" && name.find( "Cultistorb" ) != 0 )
    {
      finishInteraction( instance, player, eobj );
      return;
    }

    if( player.hasAction() || eobj.getPermissionInvisibility() ||
        instance.getState() != InstanceContentState::DutyInProgress )
      return;
    if( name == "Sealedbarrier" && !instance.getDirectorVar( Rosary ) )
    {
      Network::Util::Packet::sendChat( player, Common::ChatType::SystemMessage,
                                       "The barrier is sealed. You need the cultist rosary to break the seal." );
      return;
    }

    // The 3.35 capture uses event action 24 for all four orbs and the barrier.
    // Recheck the route, player and distance on completion. Another party member may finish first.
    if( !instance.getDungeon().isCurrentObjective( name ) )
      return;
    eventMgr().eventActionStart( player, getId(), 24,
      [ area = instance.getAsInstanceContent(), name ]( Entity::Player& user, uint32_t, uint64_t ) {
        if( auto object = area->getEObjByName( name ) )
          finishInteraction( *area, user, *object );
      }, nullptr, 0 );
  }

private:
  static void finishInteraction( InstanceContent& instance, Entity::Player& player, Entity::EventObject& eobj )
  {
    const bool visible = !eobj.getPermissionInvisibility();
    instance.getDungeon().interact( player, eobj );
    if( !visible || !eobj.getPermissionInvisibility() )
      return;

    // Stage the changed fields, then publish one coherent Director packet.
    const auto& name = eobj.getName();
    if( name == "Cultistrosary" )
    {
      instance.sendEventLogMessage( player, instance, 2031, { 2000244 } );
      instance.setDirectorVar( Checkpoints, 3 );
      instance.setVar( Rosary, 1 );
    }
    else if( name == "Sealedbarrier" )
    {
      instance.sendEventLogMessage( player, instance, 1536, { 0 } );
      instance.setVar( Barrier, 1 );
    }
    else if( name.find( "Cultistorb" ) == 0 )
    {
      const auto count = instance.getDirectorVar( OrbCount ) + 1;
      const auto bit = name == "Cultistorb" ? 2 : name == "Cultistorb_1" ? 4 : name == "Cultistorb_2" ? 8 : 16;
      instance.sendEventLogMessage( player, instance, 1537 );
      if( count == 4 )
        instance.sendEventLogMessage( player, instance, 1539 );
      instance.setDirectorVar( Remaining, count == 4 ? 1 : instance.getDirectorVar( Remaining ) & ~bit );
      instance.setDirectorVar( OrbCount, count );
      instance.setVar( Checkpoints, count == 1 ? 0 : count == 2 ? 1 : count == 3 ? 3 : 7 );
    }
  }

};

EXPOSE_SCRIPT( TheTamTaraDeepcroft );
