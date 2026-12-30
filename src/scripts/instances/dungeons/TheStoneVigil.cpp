#include <ScriptObject.h>
#include <Territory/InstanceContent.h>
#include <Actor/EventObject.h>
#include <Territory/Dungeon.h>
#include <Actor/Player.h>
#include <Actor/BNpc.h>
#include <Action/Action.h>
#include <Action/ActionResultBuilder.h>
#include <Encounter/Encounter.h>
#include <Manager/EventMgr.h>
#include <Util/UtilMath.h>

using namespace Sapphire;

class TheStoneVigil : public Sapphire::ScriptAPI::InstanceContentScript
{
  struct Lane
  {
    const char* name;
    uint32_t dragon;
    uint32_t cannon;
  };
  static constexpr Lane lanes[] = {
    { "Bertha", 4240177, 4248984 },
    { "Bertha_1", 4240179, 4248991 },
    { "Bertha_2", 4240180, 4248994 }
  };

public:
  TheStoneVigil() : Sapphire::ScriptAPI::InstanceContentScript( 11 )
  { }

  void onInit( InstanceContent& instance ) override
  {
    Entity::EventObjectPtr pEObj;

    pEObj = instance.addEObj( "Entrance", 2001869, 4239670, 4239683, 5, { -0.000510f, 3.949623f, 307.392395f }, 2.000000f, 0.000000f, 0 );
    // States -> vf_lock_on (id: 11) vf_lock_of (id: 12)
    pEObj->addCollisionBox( { -0.000510, 11.949623, 305.892395 }, -0.000000, 2.600000, 16.000000, 0.125000 );
    pEObj->addCollisionBox( { 0.019095, 11.949623, 308.892395 }, -0.000000, 2.600000, 16.000000, 0.125000 );
    pEObj->addCollisionBox( { 5.999490, 11.949623, 307.394348 }, -1.570451, 2.600000, 16.000000, 0.125000 );
    pEObj->addCollisionBox( { -6.000510, 11.949623, 307.397888 }, -1.570451, 2.600000, 16.000000, 0.125000 );
    pEObj->addCollisionBox( { -4.200510, 11.949623, 306.342407 }, -0.785398, 2.800000, 16.000000, 0.125000 );
    pEObj->addCollisionBox( { 4.199490, 11.949623, 308.442383 }, -0.785398, 2.800000, 16.000000, 0.125000 );
    pEObj->addCollisionBox( { 4.199490, 11.949623, 306.342407 }, 0.785398, 2.800000, 16.000000, 0.125000 );
    pEObj->addCollisionBox( { -4.200510, 11.949623, 308.442383 }, 0.785398, 2.800000, 16.000000, 0.125000 );
    pEObj = instance.addEObj( "Exit", 2001871, 4239710, 4239714, 4, { 0.004404f, 0.076945f, -268.716095f }, 1.000000f, 0.000000f, 0 );
    // States -> vf_htras1_on (id: 2) vf_htras1_of (id: 3)
    pEObj = instance.addEObj( "sgvf_w_lvd_b0118_r1d1", 2001873, 4239720, 4239721, 4, { -0.625671f, 3.829956f, 136.461395f }, 0.991760f, 0.000048f, 0 );
    // States -> vf_bextwall_on (id: 3) vf_bextwall_of (id: 4)
    // Use the bound shared group's local axes. The Koshchei seal and both fire
    // walls have a quarter turn that isn't present on their event objects.
    pEObj->addCollisionBox( { 0.f, 3.1f, 0.f }, Common::Vector3{}, 7.5f, 3.3f, 0.75f );
    pEObj->setHideMask( 7 );
    pEObj->setSpawnFlag( 1 );
    pEObj->setBarrier( false );
    pEObj = instance.addEObj( "sgvf_w_lvd_b0118", 2001875, 4239782, 4239792, 4, { 20.559681f, 3.949919f, -80.277771f }, 0.991760f, 0.000048f, 0 );
    // States -> vf_bextwall_on (id: 3) vf_bextwall_of (id: 4)
    pEObj->addCollisionBox( { 0.f, 2.5f, 0.f }, Common::Vector3{}, 7.5f, 4.f, 0.75f );
    pEObj->setHideMask( 7 );
    pEObj->setSpawnFlag( 1 );
    pEObj->setBarrier( false );
    pEObj = instance.addEObj( "sgvf_w_lvd_b0118_r1d1_1", 2001877, 4239838, 4239846, 4, { 0.816688f, 4.854907f, -223.199707f }, 1.000000f, 0.000000f, 0 );
    // States -> vf_bextwall_on (id: 3) vf_bextwall_of (id: 4)
    pEObj->addCollisionBox( { 0.f, 3.1f, 0.f }, Common::Vector3{}, 7.5f, 3.3f, 0.75f );
    pEObj->setHideMask( 7 );
    pEObj->setSpawnFlag( 1 );
    pEObj->setBarrier( false );
    pEObj = instance.addEObj( "Shortcut", 2000700, 0, 4240026, 4, { 3.484173f, 4.000121f, 298.130005f }, 1.000000f, 0.000000f, 0 );
    pEObj = instance.addEObj( "sgbg_r1d1_t1_fwal1", 2001878, 4239736, 4240037, 4, { 0.228821f, 3.982544f, 95.231567f }, 0.991760f, 0.000048f, 0 );
    // States -> fire_on (id: 4) fire_of (id: 5)
    pEObj->addCollisionBox( { 0.f, 6.f, 0.f }, Common::Vector3{}, 0.5f, 6.f, 9.f );
    pEObj->setHideMask( 7 );
    pEObj = instance.addEObj( "sgbg_r1d1_t1_fwal1_1", 2001879, 4239917, 4240042, 4, { -0.137390f, -0.076355f, -90.104553f }, 0.991760f, 0.000048f, 0 );
    // States -> fire_on (id: 4) fire_of (id: 5)
    pEObj->addCollisionBox( { 0.f, 6.f, 0.f }, Common::Vector3{}, 0.5f, 6.f, 9.f );
    pEObj->setHideMask( 7 );
    pEObj = instance.addEObj( "Strongroomgate", 2001880, 4172415, 4240048, 4, { -0.022534f, 4.052033f, -215.388901f }, 1.000000f, 0.000000f, 0 );
    pEObj->setHideMask( 7 );
    pEObj->addCollisionBox( { -0.022534, 9.761241, -215.207779 }, -0.000000, 3.686100, 6.280203, 0.195270 );
    pEObj = instance.addEObj( "Blizzard1", 2001881, 4240140, 4240146, 2, { 24.440000f, 0.000000f, -16.330000f }, 1.000000f, 0.000000f, 0 );
    // States -> snow_of (id: 2) snow_on (id: 3)
    pEObj->setHideMask( 7 );
    pEObj->setAnimation( 2 );
    pEObj->toggleNameHidden( true );
    pEObj->setHidden( true );
    pEObj = instance.addEObj( "Blizzard2", 2001882, 4240143, 4240147, 2, { 24.210000f, -0.390000f, -119.590000f }, 1.000000f, 0.000000f, 0 );
    // States -> snow_of (id: 2) snow_on (id: 3)
    pEObj->setHideMask( 7 );
    pEObj->setAnimation( 2 );
    pEObj->toggleNameHidden( true );
    pEObj->setHidden( true );
    pEObj = instance.addEObj( "Blizzard3", 2001883, 4240145, 4240148, 2, { 24.280000f, -0.020000f, -168.050000f }, 1.000000f, 0.000000f, 0 );
    // States -> snow_of (id: 2) snow_on (id: 3)
    pEObj->setHideMask( 7 );
    pEObj->setAnimation( 2 );
    pEObj->toggleNameHidden( true );
    pEObj->setHidden( true );
    pEObj = instance.addEObj( "Bertha", 2001884, 0, 4240186, 4, { 56.748291f, 4.989685f, -86.472900f }, 0.991760f, 1.040362f, 0 );
    pEObj = instance.addEObj( "Bertha_1", 2001885, 0, 4240187, 4, { 58.899940f, 4.989685f, -79.857857f }, 0.991760f, 1.535637f, 0 );
    pEObj = instance.addEObj( "Bertha_2", 2001886, 0, 4240188, 4, { 56.935600f, 5.003687f, -73.150261f }, 0.991760f, 1.076136f, 0 );

    instance.getDungeon().load( "stoneVigil" );
    // The EObjs own the interaction. The cannon models stay in the windows
    // even after Koshchei falls, so they belong to the instance.
    for( const auto& lane : lanes )
    {
      auto cannon = instance.createBNpcFromLayoutIdNoPush( lane.cannon, 1, Common::Enemy );
      if( !cannon )
        throw std::runtime_error( "Missing Bertha model in the Stone Vigil layout" );
      cannon->resetFlags( Entity::PassiveObject | Entity::Untargetable | Entity::Invincible );
      cannon->setInvincibilityType( Common::InvincibilityIgnoreDamage );
      instance.pushActor( cannon );
    }
  }

  void onTalk( InstanceContent& instance, Entity::Player& player, Entity::EventObject& eobj, uint32_t eventId ) override
  {
    // Each Bertha faces a different window and pairs with its cannon and dragon lane.
    for( const auto& lane : lanes )
    {
      if( eobj.getName() != lane.name )
        continue;
      auto fight = instance.getEncounter( "Koshchei" );
      if( !fight || fight->getStatus() != World::Encounter::EncounterStatus::ACTIVE ||
          !instance.isPlayerBound( player.getId() ) || player.getTerritoryId() != instance.getGuId() ||
          eobj.getPermissionInvisibility() || !player.isAlive() || player.hasAction() ||
          Common::Util::distance( player.getPos(), eobj.getPos() ) > 7.f )
        return;
      auto cannon = instance.getActiveBNpcByLayoutId( lane.cannon );
      auto dragon = fight->getBNpc( lane.dragon );
      if( !cannon || !cannon->isAlive() || !dragon || !dragon->isAlive() || dragon->hasFlag( Entity::PassiveObject ) )
        return;
      const auto dragonId = dragon->getId();
      const auto cannonId = cannon->getId();
      eventMgr().eventActionStart( player, eventId, 24,
        [ area = instance.getAsInstanceContent(), eobjName = std::string( eobj.getName() ), lane = lane,
          dragonId, cannonId ]( Entity::Player& user, uint32_t, uint64_t )
        {
          if( user.getTerritoryId() != area->getGuId() || !area->isPlayerBound( user.getId() ) ||
              !user.isAlive() )
            return;
          auto object = area->getEObjByName( eobjName );
          if( !object || object->getPermissionInvisibility() ||
              Common::Util::distance( user.getPos(), object->getPos() ) > 7.f )
            return;
          auto fight = area->getEncounter( "Koshchei" );
          if( !fight || fight->getStatus() != World::Encounter::EncounterStatus::ACTIVE )
            return;
          auto cannon = area->getActiveBNpcByLayoutId( lane.cannon );
          auto dragon = fight->getBNpc( lane.dragon );
          if( !cannon || cannon->getId() != cannonId || !cannon->isAlive() ||
              !dragon || dragon->getId() != dragonId || !dragon->isAlive() ||
              dragon->hasFlag( Entity::PassiveObject ) )
            return;
          if( auto current = dragon->getCurrentAction(); current && current->getId() == 1028 )
          {
            current->interrupt();
            dragon->setCurrentAction( nullptr );
          }
          // Isgebind flies away. A combat death would leave a corpse, award kill
          // credit and interrupt the retreat timeline with the death animation.
          dragon->hateListClear();
          dragon->setFlag( Entity::PassiveObject );
          // Action 1344 uses the m0167 shot (1711) and needs the actual target
          // for its impact effect. No damage roll or kill reward is involved.
          World::Action::ActionResultBuilder shot( cannon, 1344, 1.f, area->getNextActionResultId(), 0 );
          shot.setMainTarget( dragon->getId() );
          shot.sendActionResults( { dragon } );
        }, nullptr, 0 );
      return;
    }
    instance.getDungeon().interact( player, eobj );
  }
};

EXPOSE_SCRIPT( TheStoneVigil );
