#include <ScriptObject.h>
#include <Territory/InstanceContent.h>
#include <Actor/EventObject.h>
#include <Territory/Dungeon.h>
#include <Encounter/Encounter.h>

using namespace Sapphire;

class CuttersCry : public Sapphire::ScriptAPI::InstanceContentScript
{
public:
  CuttersCry() : Sapphire::ScriptAPI::InstanceContentScript( 12 )
  { }

  void onInit( InstanceContent& instance ) override
  {
    Entity::EventObjectPtr pEObj;

    pEObj = instance.addEObj( "Entrance", 2000182, 4222581, 4222582, 5, { 263.888306f, -0.101790f, 157.188995f }, 1.000000f, 0.000000f, 0 );
    // States -> vf_lock_on (id: 11) vf_lock_of (id: 12)
    pEObj->addCollisionBox( { 263.888306, 1.898210, 154.188995 }, -0.000000, 1.300000, 4.000000, 0.250000 );
    pEObj->addCollisionBox( { 263.898102, 1.898210, 160.188995 }, -0.000000, 1.300000, 4.000000, 0.250000 );
    pEObj->addCollisionBox( { 266.888306, 1.898210, 157.192886 }, -1.570451, 1.300000, 4.000000, 0.250000 );
    pEObj->addCollisionBox( { 260.888306, 1.898210, 157.199966 }, -1.570451, 1.300000, 4.000000, 0.250000 );
    pEObj->addCollisionBox( { 261.788300, 1.898210, 155.088989 }, -0.785398, 1.400000, 4.000000, 0.250000 );
    pEObj->addCollisionBox( { 265.988312, 1.898210, 159.289001 }, -0.785398, 1.400000, 4.000000, 0.250000 );
    pEObj->addCollisionBox( { 265.988312, 1.898210, 155.088989 }, 0.785398, 1.400000, 4.000000, 0.250000 );
    pEObj->addCollisionBox( { 261.788300, 1.898210, 159.289001 }, 0.785398, 1.400000, 4.000000, 0.250000 );
    pEObj = instance.addEObj( "Shortcut", 2000700, 0, 4222583, 4, { 265.520508f, 0.002038f, 142.558197f }, 1.000000f, 0.000000f, 0 );
    pEObj = instance.addEObj( "Shiftingsands", 2000460, 4279880, 4222607, 4, { 259.501709f, -3.500300f, 88.085403f }, 1.000000f, 0.000000f, 0 );
    // States -> vf_on (id: 2) disp_on (id: 3) disp_of (id: 4)
    pEObj = instance.addEObj( "Shiftingsands_1", 2000461, 4279889, 4222614, 4, { 79.087517f, 0.289220f, 152.208694f }, 0.991760f, 0.000048f, 0 );
    // States -> vf_on (id: 2) disp_on (id: 3) disp_of (id: 4)
    pEObj = instance.addEObj( "sgvf_w_lvd_b0118", 2000462, 4222616, 4222617, 4, { -46.215149f, 6.077029f, 159.979706f }, 1.000000f, 0.000000f, 0 );
    // States -> vf_bextwall_on (id: 3) vf_bextwall_of (id: 4)
    pEObj->addCollisionBox( { -46.215149, 8.577029, 159.979706 }, -0.000000, 7.500000, 4.000000, 0.750000 );
    pEObj = instance.addEObj( "Shiftingsands_2", 2000464, 4279890, 4222623, 4, { -8.133057f, -5.813782f, 215.716797f }, 0.991760f, 0.000048f, 0 );
    // States -> vf_on (id: 2) disp_on (id: 3) disp_of (id: 4)
    pEObj = instance.addEObj( "Shiftingsands_3", 2000465, 4279892, 4222625, 4, { 301.838593f, -0.717224f, -111.039902f }, 0.991760f, 0.000048f, 0 );
    // States -> vf_on (id: 2) disp_on (id: 3) disp_of (id: 4)
    pEObj = instance.addEObj( "Shiftingsands_4", 2000466, 4279893, 4222627, 4, { 319.020294f, 0.259338f, -232.654297f }, 0.991760f, 0.000048f, 0 );
    // States -> vf_on (id: 2) disp_on (id: 3) disp_of (id: 4)
    pEObj = instance.addEObj( "sgvf_w_lvd_b0118_1", 2000467, 4374288, 4222630, 4, { -146.843597f, -0.005151f, 184.227493f }, 1.000000f, 0.000000f, 0 );
    // States -> vf_bextwall_on (id: 3) vf_bextwall_of (id: 4)
    pEObj->addCollisionBox( { -146.843597, 2.494849, 184.227493 }, -0.000000, 7.500000, 4.000000, 0.750000 );
    pEObj = instance.addEObj( "Shiftingsands_5", 2000469, 4279894, 4222639, 4, { -144.457199f, -3.646973f, 134.843994f }, 0.991760f, 0.000048f, 0 );
    // States -> vf_on (id: 2) disp_on (id: 3) disp_of (id: 4)
    pEObj = instance.addEObj( "sgvf_w_lvd_b0118_2", 2000471, 4222648, 4222650, 4, { -182.117905f, -0.203522f, -160.895706f }, 1.000000f, 0.000000f, 0 );
    // States -> vf_bextwall_on (id: 3) vf_bextwall_of (id: 4)
    pEObj->addCollisionBox( { -182.117905, 2.296479, -160.895706 }, -0.000000, 7.500000, 4.000000, 0.750000 );
    pEObj = instance.addEObj( "Exit", 2000139, 0, 4222654, 4, { -180.661194f, -4.240662f, -222.797607f }, 1.000000f, 0.000000f, 0 );

    instance.registerEncounterDefinition( World::Encounter::EncounterDefinition::load( "dungeons/cuttersCry/Sands" ),
                                          instance.getAsInstanceContent() )->init();
    instance.getDungeon().load( "cuttersCry" );
  }

  void onTalk( InstanceContent& instance, Entity::Player& player, Entity::EventObject& eobj, uint32_t eventId ) override
  {
    instance.getDungeon().interact( player, eobj );
  }
};

EXPOSE_SCRIPT( CuttersCry );
