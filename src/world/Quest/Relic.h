#pragma once

#include <Actor/Player.h>
#include <Inventory/Item.h>

namespace Sapphire::World::Relic
{
  struct Enemy { uint32_t base, name; };
  struct Weapon
  {
    uint32_t quest;
    Common::ClassJob job;
    uint32_t coffer, precursor, materiaItem, unfinished;
    Enemy enemies[ 3 ];
    // Base, Zenith, Atma, Animus, Novus, Nexus, Zodiac and Zeta main hands.
    uint32_t stages[ 8 ];
  };

  inline constexpr Weapon weapons[] = {
    { 66655, Common::ClassJob::Warrior, 2002491, 1810, 5681, 1805,
      { { 756, 1833 }, { 755, 1832 }, { 757, 1834 } }, { 1816, 6259, 7826, 7836, 7865, 8651, 9493, 10056 } },
    { 66656, Common::ClassJob::Paladin, 2002492, 1670, 5681, 1665,
      { { 739, 1837 }, { 740, 1839 }, { 742, 1840 } }, { 1675, 6257, 7824, 7834, 7863, 8649, 9491, 10054 } },
    { 66657, Common::ClassJob::Monk, 2002493, 1740, 5671, 1735,
      { { 739, 1837 }, { 740, 1839 }, { 741, 1838 } }, { 1746, 6258, 7825, 7835, 7864, 8650, 9492, 10055 } },
    { 66658, Common::ClassJob::Dragoon, 2002494, 1879, 5671, 1874,
      { { 748, 1843 }, { 750, 1845 }, { 749, 1844 } }, { 1885, 6260, 7827, 7837, 7866, 8652, 9494, 10057 } },
    { 66659, Common::ClassJob::Blackmage, 2002495, 2102, 5676, 2135,
      { { 756, 1833 }, { 758, 1835 }, { 757, 1834 } }, { 2140, 6263, 7830, 7840, 7869, 8655, 9497, 10060 } },
    { 66660, Common::ClassJob::Whitemage, 2002496, 2049, 5721, 2046,
      { { 756, 1833 }, { 758, 1835 }, { 757, 1834 } }, { 2052, 6262, 7829, 7839, 7868, 8654, 9496, 10059 } },
    { 66661, Common::ClassJob::Bard, 2002497, 1949, 5666, 1944,
      { { 748, 1843 }, { 750, 1845 }, { 747, 1842 } }, { 1955, 6261, 7828, 7838, 7867, 8653, 9495, 10058 } },
    { 66662, Common::ClassJob::Summoner, 2002498, 2202, 5676, 2191,
      { { 764, 69 }, { 763, 68 }, { 762, 67 } }, { 2213, 6264, 7831, 7841, 7870, 8656, 9498, 10061 } },
    { 66663, Common::ClassJob::Scholar, 2002499, 2201, 5721, 2192,
      { { 767, 1829 }, { 766, 1828 }, { 768, 1830 } }, { 2214, 6265, 7832, 7842, 7871, 8657, 9499, 10062 } },
    { 67115, Common::ClassJob::Ninja, 2003951, 9224, 5666, 7887,
      { { 767, 1829 }, { 766, 1828 }, { 768, 1830 } }, { 7888, 9250, 9251, 9252, 9253, 9254, 9501, 10064 } }
  };

  constexpr const Weapon* weapon( uint32_t id )
  {
    for( const auto& w : weapons )
      if( w.quest == id )
        return &w;
    return nullptr;
  }

  constexpr bool isQuest( uint32_t id )
  {
    return weapon( id ) || id == 66241 || id == 66971 || id == 66972 || id == 66998 || id == 67000 ||
           id == 66676 || id == 66677 || id == 65742 || ( id >= 65892 && id <= 65897 ) ||
           id == 66096 || id == 66097 || id == 67823 || id == 67206;
  }

  constexpr unsigned requiredStage( uint32_t id )
  {
    switch( id )
    {
      case 66971: return 1;
      case 66972: return 2;
      case 66998:
      case 67000: return 3;
      case 65742: return 4;
      case 65892:
      case 65897: return 5;
      case 66096: return 6;
      case 66097: return 7;
      default: return 0;
    }
  }

  inline bool owns( Entity::Player& player, uint32_t id )
  {
    Inventory::InventoryContainerPair location{};
    return player.findFirstItemWithId( id, location, { Common::Bag0, Common::Bag1, Common::Bag2, Common::Bag3,
        Common::ArmoryMain, Common::ArmoryOff, Common::GearSet0, Common::HandIn } );
  }

  constexpr bool commission( uint32_t id )
  {
    return id >= 65893 && id <= 65896;
  }

  inline bool eligible( Entity::Player& player, uint32_t id )
  {
    if( id == TribalJournal::morbidMotivation )
      return player.tribalJournal().morbidTurnInDay < TribalJournal::today();
    if( weapon( id ) )
    {
      for( const auto& w : weapons )
        if( player.hasQuest( w.quest ) )
          return false;
    }
    // A later job can earn another set of materials. Replaying a commission
    // must not clear the original story flag, even if the player abandons it.
    if( commission( id ) && player.isQuestCompleted( id ) )
    {
      auto main = player.getEquippedWeapon();
      for( const auto& w : weapons )
        if( main && player.getClass() == w.job && main->getId() == w.stages[ 5 ] && player.isQuestCompleted( w.quest ) )
          return !owns( player, 9506 + id - 65893 ) && !owns( player, w.stages[ 6 ] ) && !owns( player, w.stages[ 7 ] );
      return false;
    }
    if( id == 65897 )
      for( uint32_t part = 65893; part <= 65896; ++part )
        if( !player.isQuestCompleted( part ) )
          return false;
    if( id == 67823 )
    {
      // The alternate ending accepts the final replicas, including both
      // pieces of the Paladin set. The client excludes the original ending.
      auto main = player.getEquippedWeapon();
      if( !main || main->getId() < 12124 || main->getId() > 12205 || ( main->getId() - 12124 ) % 9 )
        return false;
      auto shield = player.getItemAt( Common::GearSet0, Common::GearSetSlot::OffHand );
      return main->getId() != 12124 || ( shield && shield->getId() == 12213 );
    }
    const auto stage = requiredStage( id );
    if( !stage )
      return true;
    auto main = player.getEquippedWeapon();
    for( const auto& w : weapons )
      if( main && player.getClass() == w.job && main->getId() == w.stages[ stage ] && player.isQuestCompleted( w.quest ) )
        return true;
    return false;
  }

  // Territory order follows the twelve consecutive item IDs in Up in Arms.
  constexpr uint32_t atma( uint16_t territory )
  {
    constexpr uint16_t areas[] = { 148, 146, 139, 152, 145, 134, 140, 180, 135, 154, 141, 138 };
    for( size_t i = 0; i < std::size( areas ); ++i )
      if( areas[ i ] == territory )
        return 7851 + static_cast< uint32_t >( i );
    return 0;
  }

  inline constexpr uint32_t shields[] = { 2306, 6266, 7833, 7843, 7872, 8658, 9500, 10063 };
  inline constexpr uint32_t unlocks[] = { 0, 0, 66971, 66972, 67000, 65742, 65897, 66096 };

  inline const Weapon* current( Entity::Player& player )
  {
    for( const auto& w : weapons )
      if( player.getClass() == w.job && player.isQuestCompleted( w.quest ) )
        return &w;
    return nullptr;
  }

  // The offline campaign uses new clears with the preceding weapon equipped
  // in place of client systems for books, light and mahatmas.
  constexpr unsigned dutyStage( uint32_t content )
  {
    return content == 14 ? 3 : content == 27 ? 5 : content == 20024 ? 7 : 0;
  }

  inline void awardUpgrade( Entity::Player& player, uint32_t content )
  {
    const auto stage = dutyStage( content );
    if( !stage || !player.getCharacterId() || !player.isQuestCompleted( unlocks[ stage ] ) )
      return;
    auto w = current( player );
    if( !w )
      return;
    auto earn = [ & ]( uint16_t slot, const uint32_t* chain ) {
      auto equipped = player.getItemAt( Common::GearSet0, slot );
      if( equipped && equipped->getId() == chain[ stage - 1 ] && !owns( player, chain[ stage ] ) )
        player.addItem( chain[ stage ] );
    };
    earn( Common::GearSetSlot::MainHand, w->stages );
    if( w->job == Common::ClassJob::Paladin )
      earn( Common::GearSetSlot::OffHand, shields );
  }

  inline bool credit( Quest& quest, uint32_t duty, Common::ClassJob job, uint32_t mainHand )
  {
    const auto* w = weapon( 65536u + quest.getId() );
    if( !w || w->job != job )
      return false;
    const auto seq = quest.getSeq();
    switch( seq )
    {
      case 4: if( duty != 20019 ) return false; break;
      case 7: if( duty != 14 ) return false; break;
      case 12: if( duty != 20020 || mainHand != w->unfinished ) return false; break;
      case 15: if( duty != 20004 ) return false; break;
      case 16: if( duty != 20006 ) return false; break;
      case 17: if( duty != 20005 ) return false; break;
      default: return false;
    }
    if( seq != 12 )
      quest.setUI8BH( 1 );
    if( seq >= 16 )
      quest.setUI8BL( 1 );
    if( seq == 17 )
      quest.setUI8CH( 1 );
    quest.setSeq( seq + 1 );
    return true;
  }
}
