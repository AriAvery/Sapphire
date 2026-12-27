#pragma once

#include <DetourNavMeshBuilder.h>
#include <DetourTileCache.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <istream>
#include <map>
#include <ostream>
#include <vector>

namespace Sapphire::Common::Navi
{
  // Version 2 places the drop definitions before the compressed tiles. Detour
  // regenerates polygons from those tiles whenever an obstacle changes.
  constexpr int FallMeshVersion = 2;
  constexpr unsigned short FallFlag = 0x80;

  class FallLinks
  {
    using Key = std::array< int, 3 >;
    struct Tile
    {
      std::vector< float > vertices, radii;
      std::vector< unsigned char > directions, areas;
      std::vector< unsigned short > flags;
      std::vector< unsigned int > ids;
    };
    std::map< Key, Tile > tiles;
    uint32_t count = 0;

  public:
    void add( int x, int y, int layer, const float* start, const float* end )
    {
      auto& tile = tiles[ { x, y, layer } ];
      tile.vertices.insert( tile.vertices.end(), start, start + 3 );
      tile.vertices.insert( tile.vertices.end(), end, end + 3 );
      tile.radii.push_back( 0.3f );
      tile.directions.push_back( 0 ); // Never DT_OFFMESH_CON_BIDIR.
      tile.areas.push_back( AREA_GROUND );
      tile.flags.push_back( FLAG_WALK | FallFlag );
      tile.ids.push_back( ++count );
    }

    void apply( dtNavMeshCreateParams& params ) const
    {
      auto it = tiles.find( { params.tileX, params.tileY, params.tileLayer } );
      if( it == tiles.end() )
        return;
      const auto& t = it->second;
      params.offMeshConVerts = t.vertices.data();
      params.offMeshConRad = t.radii.data();
      params.offMeshConDir = t.directions.data();
      params.offMeshConAreas = t.areas.data();
      params.offMeshConFlags = t.flags.data();
      params.offMeshConUserID = t.ids.data();
      params.offMeshConCount = static_cast< int >( t.ids.size() );
    }

    bool rebuild( dtTileCache& cache, dtNavMesh& mesh ) const
    {
      for( const auto& entry : tiles )
      {
        const auto& k = entry.first;
        auto tile = cache.getTileAt( k[ 0 ], k[ 1 ], k[ 2 ] );
        if( !tile || dtStatusFailed( cache.buildNavMeshTile( cache.getTileRef( tile ), &mesh ) ) )
          return false;
      }
      return matches( mesh );
    }

    template< typename Visitor >
    void visit( const dtNavMesh& mesh, Visitor visitor ) const
    {
      for( const auto& entry : tiles )
      {
        const auto& k = entry.first;
        auto tile = mesh.getTileAt( k[ 0 ], k[ 1 ], k[ 2 ] );
        if( !tile )
          continue;
        for( int i = 0; i < tile->header->offMeshConCount; ++i )
        {
          const auto& link = tile->offMeshCons[ i ];
          visitor( mesh.getPolyRefBase( tile ) | link.poly, link.pos );
        }
      }
    }

    bool matches( const dtNavMesh& mesh ) const
    {
      // A stale cache can also contain extra drops, even for a fenced map
      // whose current definition has no links at all.
      size_t actual = 0;
      for( int i = 0; i < mesh.getMaxTiles(); ++i )
      {
        const auto* tile = mesh.getTile( i );
        if( tile && tile->header )
          actual += tile->header->offMeshConCount;
      }
      if( actual != count )
        return false;
      for( const auto& entry : tiles )
      {
        const auto& k = entry.first;
        auto tile = mesh.getTileAt( k[ 0 ], k[ 1 ], k[ 2 ] );
        const auto& t = entry.second;
        if( !tile || tile->header->offMeshConCount != static_cast< int >( t.ids.size() ) )
          return false;
        for( size_t i = 0; i < t.ids.size(); ++i )
        {
          const auto& link = tile->offMeshCons[ i ];
          if( link.flags || !( tile->polys[ link.poly ].flags & FallFlag ) || !std::equal( link.pos, link.pos + 6, t.vertices.data() + i * 6 ) )
            return false;
          // Counts alone miss a detached end when a cross-tile link pool fills.
          unsigned ends = 0;
          for( auto k = tile->polys[ link.poly ].firstLink; k != DT_NULL_LINK; k = tile->links[ k ].next )
            if( tile->links[ k ].edge < 2 )
              ends |= 1u << tile->links[ k ].edge;
          if( ends != 3 )
            return false;
        }
      }
      return true;
    }

    void write( std::ostream& out ) const
    {
      out.write( reinterpret_cast< const char* >( &count ), sizeof( count ) );
      for( const auto& entry : tiles )
      {
        const auto& t = entry.second;
        for( size_t i = 0; i < t.ids.size(); ++i )
        {
          out.write( reinterpret_cast< const char* >( entry.first.data() ), 3 * sizeof( int ) );
          out.write( reinterpret_cast< const char* >( t.vertices.data() + i * 6 ), 6 * sizeof( float ) );
        }
      }
    }

    bool read( std::istream& in )
    {
      uint32_t n = 0;
      if( !in.read( reinterpret_cast< char* >( &n ), sizeof( n ) ) || n > 1000000 )
        return false;
      for( uint32_t i = 0; i < n; ++i )
      {
        Key k{};
        float v[ 6 ];
        if( !in.read( reinterpret_cast< char* >( k.data() ), 3 * sizeof( int ) ) ||
            !in.read( reinterpret_cast< char* >( v ), sizeof( v ) ) ||
            k[ 0 ] < 0 || k[ 1 ] < 0 || k[ 2 ] < 0 ||
            !std::all_of( v, v + 6, []( float a ){ return std::isfinite( a ); } ) ||
            v[ 1 ] <= v[ 4 ] || tiles[ k ].ids.size() >= 4096 )
          return false;
        add( k[ 0 ], k[ 1 ], k[ 2 ], v, v + 3 );
      }
      return true;
    }
  };
}
