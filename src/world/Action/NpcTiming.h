#pragma once

#include <cstdint>
#include <Common.h>

namespace Sapphire::World::Action
{
  constexpr bool resistsCastControl( uint32_t action, uint32_t territory )
  {
    // Normal Weight already has two independent ground casts in flight.
    // Interrupting a scripted Garuda return restarts its cast and delays the next phase.
    return action == 650 || ( action == 644 && territory == 206 ) ||
           ( territory == 208 && ( action == 660 || action == 661 || action == 662 || action == 667 ) );
  }

  constexpr bool isDirectional( Common::CastType shape )
  {
    return shape == Common::CastType::Cone || shape == Common::CastType::Box;
  }

  // Result to first ActionIntegrity, in ms. Rounded medians from
  // docs/capture-audit/npc-timing.csv with at least 30 distinct pairs.
  // Additional scheduled skills require >=10 pairs and p90 - p10 <= 250 ms.
  // For smaller ARR samples require >=6 pairs with <=100 ms spread.
  constexpr uint32_t integrityDelayMs( bool battleNpc, uint32_t action )
  {
    if( !battleNpc )
      return 300;
    switch( action )
    {
      case 9: return 724;
      case 11: return 552;
      case 12: return 730;
      case 14: return 1098;
      case 17: return 553;
      case 21: return 1649;
      case 75: return 910;
      case 76: return 373;
      case 83: return 550;
      case 98: return 1489;
      case 119: return 1210;
      case 120: return 1068;
      case 127: return 1208;
      case 129: return 717;
      case 148: return 1169;
      case 321: return 919;
      case 370: return 914;
      case 373: return 940;
      case 387: return 919;
      case 405: return 1272;
      case 407: return 881;
      case 510: return 737;
      case 575: return 910;
      case 633: return 844;
      case 637: return 847;
      case 650: return 733; // Landslide impact, mon_sp007 frame 22.
      case 652: return 2133; // Earthen Fury impact, mon_sp009 frame 64.
      // Garuda normal 3.3 actions, impact frames at 30 fps.
      case 656: return 1333; // frame 40
      case 657: return 767;  // frame 23
      case 658: return 1100; // frame 33
      case 659: return 1067; // frame 32
      case 660: return 267;  // frame 8
      case 661: return 800;  // frame 24
      case 662: return 1233; // frame 37
      case 663: return 167;  // frame 5
      case 664: return 167;  // frame 5
      case 665: return 500;  // frame 15
      case 667: return 267;  // frame 8, same as 660
      case 720: return 2124;
      case 722: return 808;
      case 739: return 561;
      case 792: return 745;
      case 827: return 444;
      case 828: return 748;
      case 866: return 1585;
      case 870: return 590;
      case 871: return 570;
      case 872: return 563;
      case 873: return 753;
      // Stone Vigil. For actions without enough captured pairs use the
      // 3.3 action timeline's impact frame at 30 fps.
      case 901: return 567;   // Rake, frame 17
      case 902: return 1333;  // Lion's Breath, frame 40
      case 903: return 1000;  // Swinge, frame 30
      case 907: return 731;
      case 937: return 1101;
      case 965: return 878;
      case 966: return 1010;
      case 967: return 839;
      case 968: return 976;
      case 969: return 1200;
      case 970: return 1206;
      case 971: return 977;
      case 1017: return 1000; // Collapse
      case 1018: return 733;  // Spiked Tail
      case 1020: return 167;  // Typhoon pulse
      case 1021: return 733;  // Blazing Trail
      case 1022: return 1000; // Frost Breath
      case 1023: return 1067; // Sheet of Ice
      case 1024: return 167;  // Airborne Sheet of Ice
      case 1025: return 633;  // Rime Wreath
      case 1026: return 667;  // Cauterize
      case 1027: return 1533; // Touchdown impact VFX begins at frame 46
      case 1028: return 1200; // Snowfall
      case 1030: return 733;  // Corridor Blazing Trail
      // Cape Westwind 3.3 action timelines, C011 at 30 frames per second.
      case 1137: return 667;
      case 1138: return 667;
      case 1139: return 667;
      case 1140: return 867;
      case 1141: return 1033;
      case 1142: return 1333;
      case 1144: return 467;
      case 1461: return 845;
      case 1874: return 1117;
      case 1920: return 553;
      case 4368: return 913;
      case 4801: return 915;
      case 5000: return 1025;
      default: return 300;
    }
  }
}
