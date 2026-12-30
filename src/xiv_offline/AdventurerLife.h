#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace Sapphire::World::AdventurerLife
{
  constexpr size_t originalSize = 64;
  constexpr size_t rosterSize = 256;
  constexpr uint32_t journeysPerLevel = 12;

  enum Personality { Sprout, Veteran, Social, Explorer, Hunter, Completionist, Medic, Artisan };
  struct Preferences {
    int quest, hunt, duty, fate, chat, errand, dodge;
    uint32_t reactionMs;
    float pace;
  };

  // Independent percentage rolls. Even a dedicated hunter occasionally takes an errand.
  constexpr Preferences styles[] = {
    { 75, 58, 12, 35, 38, 22, 38, 850, 4.3f },
    { 55, 87, 42, 75, 18, 12, 94, 290, 5.8f },
    { 46, 35, 37, 46, 85, 35, 68, 650, 4.5f },
    { 46, 55, 10, 58, 24, 12, 72, 540, 5.6f },
    { 32, 90, 18, 98, 21,  8, 88, 350, 5.9f },
    { 96, 65, 26, 55, 31, 28, 79, 480, 5.2f },
    { 69, 54, 35, 72, 56, 20, 84, 450, 5.1f },
    { 51, 24,  8, 22, 47, 94, 52, 740, 4.6f }
  };

  struct Profile {
    std::string name;
    uint8_t race = 0;
    uint8_t job = 0;
    uint8_t level = 0;
    std::string greeting;
    Personality personality = Sprout;
    uint8_t company = 0;
    uint8_t shift = 0;
    const Preferences& style() const { return styles[ personality ]; }
    bool awake( unsigned hour ) const { return ( hour + 24 - shift ) % 24 < 16; }
  };
  using Profiles = std::array< Profile, rosterSize >;

  enum class CompanyRank : uint8_t { None, Member, Officer, Master };

  struct CompanyView
  {
    uint64_t id;
    uint8_t rank, alliance;
    uint32_t created;
    std::string name, tag, motto, master;
    std::vector< uint16_t > members;

    // Canonical membership order: members[0] is master, members[1..2] are
    // officers (if present), the remainder are members. Any id not in
    // members is unaffiliated (None).
    CompanyRank rankOf( uint16_t member ) const
    {
      const auto it = std::find( members.begin(), members.end(), member );
      if( it == members.end() )
        return CompanyRank::None;
      const auto idx = static_cast< size_t >( it - members.begin() );
      if( idx == 0 )
        return CompanyRank::Master;
      if( idx <= 2 )
        return CompanyRank::Officer;
      return CompanyRank::Member;
    }
  };

  struct Enlistment { uint8_t gc, rank; };

  inline void personalize( Profile& p, size_t index )
  {
    // Stable per roster slot, independent of observer, zone, RNG and visit order.
    const auto seed = static_cast< uint32_t >( ( index + 29 ) * 2654435761u );
    const bool healer = p.job == 6 || p.job == 24 || p.job == 28 || p.job == 33;
    p.personality = healer && seed % 3 ? Medic : static_cast< Personality >( ( seed >> 13 ) % 8 );
    if( !healer && p.personality == Medic )
      p.personality = Explorer;
    if( p.level < 10 && index % 3 == 0 )
      p.personality = Sprout;
    p.shift = ( seed >> 21 ) % 24;
  }

  // Slot order is part of the save format. New names may be overridden in adventurers.json.
  inline Profile extraProfile( size_t slot )
  {
    static constexpr const char* given[] = {
      "Liora", "Tovin", "Arlette", "Mihli", "Yura", "Ronan", "Belen", "Iona",
      "Nessa", "Wystan", "Eira", "Cael", "Renna", "Soren", "Keela", "Arden",
      "Anwen", "Milo", "Nia", "Ludo", "Suri", "Aldis", "Vera", "Elric",
      "Fenn", "Zena", "Kaya", "Cerys", "Toma", "Brina", "Elowen", "Doran" };
    static constexpr const char* family[] = {
      "Larch", "Pryce", "Voss", "Rivers", "Sable", "Sparrow", "Finch", "Holt",
      "Frost", "Gale", "Fen", "Bowen", "Nettle", "Ashford", "Bay", "Roslin",
      "Briar", "Loam", "Sedge", "Ember", "Marsh", "Hart", "Starling", "Hill" };
    constexpr uint8_t classes[] = { 1, 2, 3, 4, 5, 6, 7, 26, 29, 6, 1, 3 };
    const auto n = slot - originalSize;
    const auto name = std::string( given[ n % 32 ] ) + " " + family[ ( n * 7 + n / 32 ) % 24 ];
    return { name, static_cast< uint8_t >( ( n / 7 + n ) % 6 + 1 ), classes[ ( n * 5 + n / 12 ) % 12 ],
             static_cast< uint8_t >( 1 + ( n * 17 + n / 11 ) % 55 ), {} };
  }

  // Low-level visitors roaming a starter field zone come from the local guilds.
  // Level 15+ visitors and higher-level pockets (local enemy level 15+) are exempt.
  inline bool canRoam( uint16_t zone, uint8_t job, unsigned level, unsigned localLevel )
  {
    if( level >= 15 || localLevel >= 15 )
      return true;
    switch( zone )
    {
      case 140: case 141: // Western and Central Thanalan
        return job == 1 || job == 2 || job == 7;
      case 134: case 135: // Middle and Lower La Noscea
        return job == 3 || job == 26 || job == 29;
      case 148: case 152: case 154: // Central, East and North Shroud
        return job == 4 || job == 5 || job == 6;
      default:
        return true;
    }
  }

  inline uint8_t jobFor( uint8_t job, unsigned level )
  {
    if( level < 30 )
      return job;
    if( job >= 1 && job <= 7 )
      return job + 18;
    return job == 26 ? 27 : job == 29 ? 30 : job;
  }

  // Actual adjacent ARR territories. Outside these routes adventurers stay local.
  inline uint16_t nextZone( uint16_t zone, size_t choice )
  {
    switch( zone )
    {
      case 132: return choice % 2 ? 133 : 148;
      case 133: return choice % 2 ? 132 : 154;
      case 148: return choice % 2 ? 132 : 152;
      case 152: return 148;
      case 154: return 133;
      case 128: return choice % 2 ? 129 : 135;
      case 129: return choice % 2 ? 128 : 134;
      case 134: return 129;
      case 135: return 128;
      case 130: return choice % 2 ? 131 : 141;
      case 131: return choice % 2 ? 130 : 140;
      case 140: return 131;
      case 141: return 130;
      default: return zone;
    }
  }

  struct Memory {
    uint16_t zone = 0;
    uint16_t friendSlot = 0; // one based
    uint32_t goodwill = 0;
    uint32_t errands = 0;
    uint64_t nextTrip = 0;
    uint64_t returnAfter = 0;
  };

  struct Journal {
    std::array< uint32_t, rosterSize > journeys{};
    std::array< std::set< uint32_t >, rosterSize > completed;
    std::array< Memory, rosterSize > memory{};
    std::deque< size_t > recent;
    bool dirty = false;

    // Advance only abstract trips. Never simulate hits, give the player rewards
    // or tick hundreds of actors while their territory isn't loaded.
    unsigned advance( size_t slot, uint64_t now, bool growth )
    {
      auto& m = memory[ slot ];
      if( !m.nextTrip || now < m.nextTrip )
        return 0;
      const auto trips = std::min< uint64_t >( 6, 1 + ( now - m.nextTrip ) / 900 );
      for( size_t i = 0; i < trips; ++i )
        m.zone = nextZone( m.zone, slot + m.errands++ );
      m.nextTrip = now + 720 + slot % 360;
      if( growth )
        journeys[ slot ] += static_cast< uint32_t >( trips );
      dirty = true;
      return static_cast< unsigned >( trips );
    }

    void read( std::istream& in )
    {
      std::string line;
      if( !std::getline( in, line ) )
        return;
      const bool modern = line == "VISITORS 2";
      if( !modern )
      {
        // Original saves have 7 or 64 single counters, then slot/quest pairs.
        size_t counter = 0;
        do
        {
          std::istringstream row( line );
          uint32_t value, quest;
          if( !( row >> value ) )
            continue;
          if( row >> quest )
          {
            if( value < originalSize )
            {
              if( quest ) completed[ value ].insert( quest );
              else if( recent.size() < 7 ) recent.push_back( value );
            }
          }
          else if( counter < originalSize )
            journeys[ counter++ ] = value;
        } while( std::getline( in, line ) );
        return;
      }
      while( std::getline( in, line ) )
      {
        std::istringstream row( line );
        size_t i;
        char kind;
        if( !( row >> kind >> i ) || i >= rosterSize )
          continue;
        if( kind == 'R' && recent.size() < 7 )
          recent.push_back( i );
        if( kind != 'A' )
          continue;
        Memory m;
        uint32_t count;
        if( !( row >> count >> m.zone >> m.friendSlot >> m.goodwill >> m.errands >> m.nextTrip >> m.returnAfter ) ||
            m.friendSlot > rosterSize )
          continue;
        journeys[ i ] = count;
        memory[ i ] = m;
        uint32_t quest;
        while( row >> quest )
          completed[ i ].insert( quest );
      }
    }

    std::string write() const
    {
      std::ostringstream data;
      data << "VISITORS 2\n";
      for( size_t i = 0; i < rosterSize; ++i )
      {
        const auto& m = memory[ i ];
        if( !journeys[ i ] && completed[ i ].empty() && !m.zone && !m.goodwill && !m.friendSlot && !m.returnAfter )
          continue;
        data << "A " << i << ' ' << journeys[ i ] << ' ' << m.zone << ' ' << m.friendSlot << ' '
             << m.goodwill << ' ' << m.errands << ' ' << m.nextTrip << ' ' << m.returnAfter;
        for( auto quest : completed[ i ] )
          data << ' ' << quest;
        data << '\n';
      }
      for( auto index : recent )
        data << "R " << index << '\n';
      return data.str();
    }
  };
}
