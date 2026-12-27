#pragma once

#include "PalaceItems.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace Sapphire::World::Palace
{
  struct Ranks
  {
    uint32_t arm = 0;
    uint32_t armor = 0;
    uint32_t checkpoint = 0;
  };

  inline bool validCheckpoint( uint32_t checkpoint )
  {
    return checkpoint <= LastFloor && checkpointFloor( checkpoint );
  }

  inline std::filesystem::path progressDirectory()
  {
#ifdef _WIN32
    const auto* path = _wgetenv( L"XIV_OFFLINE_PALACE_DIR" );
#else
    const auto* path = std::getenv( "XIV_OFFLINE_PALACE_DIR" );
#endif
    return path ? std::filesystem::path( path ) : std::filesystem::path{};
  }

  inline std::string rankRecord( uint64_t character, Ranks ranks )
  {
    if( ranks.checkpoint > 0 )
      return "Palace2 " + std::to_string( character ) + " " + std::to_string( ranks.arm ) +
             " " + std::to_string( ranks.armor ) + " " + std::to_string( ranks.checkpoint ) + "\n";
    return "Palace1 " + std::to_string( character ) + " " + std::to_string( ranks.arm ) +
           " " + std::to_string( ranks.armor ) + "\n";
  }

  inline bool loadRanks( const std::filesystem::path& directory, uint64_t character, Ranks& out )
  {
    if( !character || directory.empty() )
      return false;
    const auto file = directory / std::to_string( character );
    std::error_code ec;
    if( !std::filesystem::exists( file, ec ) )
    {
      out = {};
      return !ec;
    }

    // Only accept a complete record for this character. A damaged file is not a new save.
    std::ifstream in( file, std::ios::binary );
    char bytes[ 64 ];
    in.read( bytes, sizeof( bytes ) );
    if( !in.eof() || in.bad() )
      return false;
    const std::string record( bytes, static_cast< size_t >( in.gcount() ) );
    std::istringstream input( record );
    std::string version;
    uint64_t id;
    Ranks ranks;
    if( !( input >> version >> id >> ranks.arm >> ranks.armor ) || id != character ||
        ( version != "Palace1" && version != "Palace2" ) ||
        ranks.arm > MaxRank || ranks.armor > MaxRank )
      return false;
    if( version == "Palace2" &&
        ( !( input >> ranks.checkpoint ) || !validCheckpoint( ranks.checkpoint ) ) )
      return false;
    if( record != rankRecord( character, ranks ) )
      return false;
    out = ranks;
    return true;
  }

  inline bool saveRanks( const std::filesystem::path& directory, uint64_t character, Ranks ranks )
  {
    Ranks existing;
    if( ranks.arm > MaxRank || ranks.armor > MaxRank ||
        ( ranks.checkpoint != 0 && !validCheckpoint( ranks.checkpoint ) ) ||
        !loadRanks( directory, character, existing ) ||
        ranks.arm < existing.arm || ranks.armor < existing.armor ||
        ranks.checkpoint < existing.checkpoint )
      return false;
    if( ranks.checkpoint > existing.checkpoint && ranks.checkpoint != existing.checkpoint + FloorsPerSet )
      return false;
    if( ranks.arm == existing.arm && ranks.armor == existing.armor &&
        ranks.checkpoint == existing.checkpoint )
      return true;

    std::error_code ec;
    std::filesystem::create_directories( directory, ec );
    if( ec )
      return false;
    const auto name = std::to_string( character );
    const auto temp = directory / ( name + ".tmp" );
    std::ofstream out( temp, std::ios::binary | std::ios::trunc );
    if( !out )
      return false;
    out << rankRecord( character, ranks );
    out.close();
    if( out )
    {
      std::filesystem::rename( temp, directory / name, ec );
      if( !ec )
        return true;
    }
    std::filesystem::remove( temp, ec );
    return false;
  }
}
