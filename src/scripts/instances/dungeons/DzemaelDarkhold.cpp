#include <ScriptObject.h>
#include <Territory/InstanceContent.h>
#include <Actor/EventObject.h>
#include <DatCategories/InstanceObject.h>
#include <Territory/Dungeon.h>
#include <Encounter/Encounter.h>

using namespace Sapphire;

class DzemaelDarkhold : public Sapphire::ScriptAPI::InstanceContentScript
{
public:
  DzemaelDarkhold() : Sapphire::ScriptAPI::InstanceContentScript( 13 )
  { }

  void onInit( InstanceContent& instance ) override
  {
    Entity::EventObjectPtr pEObj;

    // These two native doors have no terminal and must stream in open.
    auto openGate = [ & ]( const char* name, uint32_t baseId, uint32_t boundId, uint32_t layout,
                           const Common::Vector3& pos )
    {
      auto pGate = instance.addEObj( name, baseId, boundId, layout, eDoorState::Open, pos, 1.000000f, 0.000000f, 0 );
      pGate->toggleNameHidden( true );
      pGate->setHideMask( 7 );
      pGate->setBarrier( false );
    };

    pEObj = instance.addEObj( "Entrance", 2000182, 4229601, 4229612, 5, { -48.620270f, 19.892130f, 221.013596f }, 1.000000f, 0.000000f, 0 );
    // States -> vf_lock_on (id: 11) vf_lock_of (id: 12)
    pEObj->addCollisionBox( { -48.620270, 21.892130, 218.013596 }, -0.000000, 1.300000, 4.000000, 0.250000 );
    pEObj->addCollisionBox( { -48.610466, 21.892130, 224.013596 }, -0.000000, 1.300000, 4.000000, 0.250000 );
    pEObj->addCollisionBox( { -45.620270, 21.892130, 221.017487 }, -1.570451, 1.300000, 4.000000, 0.250000 );
    pEObj->addCollisionBox( { -51.620270, 21.892130, 221.024567 }, -1.570451, 1.300000, 4.000000, 0.250000 );
    pEObj->addCollisionBox( { -50.720268, 21.892130, 218.913589 }, -0.785398, 1.400000, 4.000000, 0.250000 );
    pEObj->addCollisionBox( { -46.520271, 21.892130, 223.113602 }, -0.785398, 1.400000, 4.000000, 0.250000 );
    pEObj->addCollisionBox( { -46.520271, 21.892130, 218.913589 }, 0.785398, 1.400000, 4.000000, 0.250000 );
    pEObj->addCollisionBox( { -50.720268, 21.892130, 223.113602 }, 0.785398, 1.400000, 4.000000, 0.250000 );
    pEObj = instance.addEObj( "Shortcut", 2000700, 0, 4229630, 4, { -44.993790f, 14.002300f, 204.521896f }, 1.000000f, 0.000000f, 0 );
    pEObj = instance.addEObj( "CellGate", 2000033, 3328371, 4229633, eDoorState::Closed, { 79.909241f, 1.268266f, 161.509598f }, 1.000000f, 0.000000f, 0 );
    pEObj->addCollisionBox( { 79.909241, 1.268266, 161.509598 }, -0.000000, 3.932497, 3.932499, 0.250000 );
    openGate( "GulletGate", 2000066, 3328664, 4229634, { 144.020004f, -6.834667f, 162.001907f } );
    pEObj = instance.addEObj( "Grandhallgate", 2000438, 3328665, 4229635, eDoorState::Closed, { 98.210373f, -6.834594f, 111.974403f }, 1.000000f, 0.000000f, 0 );
    pEObj->addCollisionBox( { 98.210373, -6.834594, 111.974403 }, -0.000000, 3.932497, 3.932499, 0.250000 );
    pEObj = instance.addEObj( "sgvf_w_lvd_b0118", 2000452, 4229638, 4229637, 4, { 76.745064f, -11.090400f, 105.321198f }, 1.000000f, 0.000000f, 0 );
    // States -> vf_bextwall_on (id: 3) vf_bextwall_of (id: 4)
    pEObj->addCollisionBox( { 76.745064, -8.590400, 105.321198 }, -0.000000, 7.500000, 4.000000, 0.750000 );
    pEObj = instance.addEObj( "Magitektransporter", 2000458, 0, 4229639, 4, { 23.358509f, -12.304620f, 57.612831f }, 1.000000f, 0.000000f, 0 );
    pEObj = instance.addEObj( "MagitekterminalI", 2000476, 4256808, 4233731, 4, { 80.927979f, 1.365243f, 173.289703f }, 1.000000f, 0.000000f, 0 );
    // States -> vf_tarmn1_on (id: 3) vf_tarmn1_of (id: 4) vf_tarmn2_on (id: 12) vf_bg_on (id: 18) vf_bg_of (id: 28)
    pEObj = instance.addEObj( "MagitekterminalIII", 2000478, 4256810, 4233733, 4, { 124.023804f, -13.794070f, 123.296898f }, 1.000000f, 0.000000f, 0 );
    // States -> vf_tarmn1_on (id: 3) vf_tarmn1_of (id: 4) vf_tarmn2_on (id: 12) vf_bg_on (id: 18) vf_bg_of (id: 28)
    pEObj = instance.addEObj( "MagitekterminalIV", 2000479, 4256811, 4233734, 4, { 140.853195f, -11.962310f, 113.256302f }, 1.000000f, 0.000000f, 0 );
    // States -> vf_tarmn1_on (id: 3) vf_tarmn1_of (id: 4) vf_tarmn2_on (id: 12) vf_bg_on (id: 18) vf_bg_of (id: 28)
    pEObj = instance.addEObj( "Magitektransporter_1", 2000474, 0, 4233741, 4, { -96.800278f, -30.000010f, -41.821941f }, 1.000000f, 0.000000f, 0 );
    pEObj = instance.addEObj( "sgvf_w_lvd_b0118_1", 2000454, 4233746, 4233744, 4, { -107.679703f, -26.639919f, -15.815070f }, 1.000000f, 0.000000f, 0 );
    // States -> vf_bextwall_on (id: 3) vf_bextwall_of (id: 4)
    pEObj->addCollisionBox( { -107.679703, -24.139919, -15.815070 }, -0.000000, 7.500000, 4.000000, 0.750000 );
    // No trigger: the client defaults this door to closed and blocks the Taulurd approach after the first transporter.
    openGate( "TaulurdGate", 2000487, 4184823, 4233750, { -111.157799f, -22.833250f, 2.271249f } );
    pEObj = instance.addEObj( "HoldGate", 2000488, 4233760, 4233762, 4, { 13.842580f, -15.160090f, -143.072693f }, 1.000000f, 0.000000f, 0 );
    // States -> vf_baria_on (id: 1) vf_baria_off (id: 2)
    pEObj->addCollisionBox( { 13.842580, -15.160090, -143.072693 }, -0.000000, 6.000000, 6.000000, 1.000000 );
    pEObj = instance.addEObj( "MagitekterminalVIII", 2000483, 4256818, 4233766, 4, { -16.049601f, -17.297310f, -177.329498f }, 0.991760f, 0.000048f, 0 );
    // States -> vf_tarmn1_on (id: 3) vf_tarmn1_of (id: 4) vf_tarmn2_on (id: 12) vf_bg_on (id: 18) vf_bg_of (id: 28)
    pEObj = instance.addEObj( "MagitekterminalIX", 2000484, 4256819, 4233768, 4, { -14.914310f, -21.075211f, -144.145996f }, 1.000000f, 0.000000f, 0 );
    // States -> vf_tarmn1_on (id: 3) vf_tarmn1_of (id: 4) vf_tarmn2_on (id: 12) vf_bg_on (id: 18) vf_bg_of (id: 28)
    pEObj = instance.addEObj( "sgvf_w_lvd_b0118_2", 2000456, 4233771, 4233770, 4, { 55.222290f, -35.782471f, -150.255600f }, 0.991760f, 0.000048f, 0 );
    // States -> vf_bextwall_on (id: 3) vf_bextwall_of (id: 4)
    pEObj->addCollisionBox( { 55.222408, -33.303070, -150.255722 }, 0.000048, 7.438202, 3.967041, 0.743820 );
    pEObj = instance.addEObj( "Exit", 2000139, 0, 4233773, 4, { 79.243332f, -38.930771f, -182.480194f }, 1.000000f, 0.000000f, 0 );
    pEObj = instance.addEObj( "sgvf_r1r1_b0173", 2000276, 4255636, 4255649, 4, { 36.155140f, 8.079000f, 207.374298f }, 1.000000f, 0.000000f, 0 );
    // States -> vfbright_b_on (id: 5) vfbright_b_off (id: 6)
    pEObj = instance.addEObj( "sgvf_r1r1_b0173_1", 2000276, 4255639, 4255651, 4, { 112.091797f, -3.877179f, 176.216904f }, 1.000000f, 0.000000f, 0 );
    // States -> vfbright_b_on (id: 5) vfbright_b_off (id: 6)
    pEObj = instance.addEObj( "sgvf_r1r1_b0173_2", 2000276, 4255640, 4255652, 4, { 139.427399f, -10.726720f, 108.501404f }, 1.000000f, 0.000000f, 0 );
    // States -> vfbright_b_on (id: 5) vfbright_b_off (id: 6)
    pEObj = instance.addEObj( "sgvf_r1r1_b0173_3", 2000276, 4255644, 4255653, 4, { 67.860687f, -14.328120f, 84.076920f }, 1.000000f, 0.000000f, 0 );
    // States -> vfbright_b_on (id: 5) vfbright_b_off (id: 6)
    pEObj = instance.addEObj( "sgvf_r1r1_b0173_4", 2000276, 4255645, 4255654, 4, { 51.562908f, -11.769940f, 111.841400f }, 1.000000f, 0.000000f, 0 );
    // States -> vfbright_b_on (id: 5) vfbright_b_off (id: 6)
    pEObj = instance.addEObj( "sgvf_r1r1_b0173_5", 2000276, 4255646, 4255655, 4, { 18.496250f, -15.965690f, 87.930252f }, 1.000000f, 0.000000f, 0 );
    // States -> vfbright_b_on (id: 5) vfbright_b_off (id: 6)
    pEObj = instance.addEObj( "sgvf_r1r1_b0173_6", 2000276, 4255648, 4255656, 4, { 19.309570f, -10.954800f, 51.356911f }, 1.000000f, 0.000000f, 0 );
    // States -> vfbright_b_on (id: 5) vfbright_b_off (id: 6)

    instance.registerEncounterDefinition( World::Encounter::EncounterDefinition::load( "dungeons/dzemaelDarkhold/Darkhold" ),
                                          instance.getAsInstanceContent() )->init();
    instance.getDungeon().load( "dzemaelDarkhold" );
  }

  void onTalk( InstanceContent& instance, Entity::Player& player, Entity::EventObject& eobj, uint32_t eventId ) override
  {
    instance.getDungeon().interact( player, eobj );
  }
};

EXPOSE_SCRIPT( DzemaelDarkhold );
