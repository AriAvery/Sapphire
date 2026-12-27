#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <DetourNavMeshQuery.h>

#include "FallLinks.h"
#include "../../xiv_offline/GroundMesh.h"
#include "recastnavigation/Detour/Include/DetourNavMesh.h"

namespace Sapphire::Common::Navi
{
  inline void generateFalls( const dtNavMesh& mesh, const GroundMesh& ground,
                             const GroundMesh& collision, FallLinks& links )
  {
    dtNavMeshQuery query;
    if( dtStatusFailed( query.init( &mesh, 128 ) ) || ground.empty() || collision.empty() )
      throw std::runtime_error( "Missing fall query or collision data" );
    dtQueryFilter filter;
    filter.setIncludeFlags( FLAG_WALK );

    // Recast erodes each side by about 0.6 units. Stay close to the lip
    // and require a supported floor directly below the start of free fall.
    constexpr float reach = 2.f;
    constexpr float kSampleStep = 1.5f;
    const auto landing = [&]( const float* start, float nx, float nz, float* end )
    {
      float floor;
      if( !ground.getHeight( start[ 0 ], start[ 1 ], start[ 2 ], floor ) ||
          std::abs( floor - start[ 1 ] ) > 0.5f )
        return false;
      const float center[]{ start[ 0 ] + reach * nx, start[ 1 ] - 8.f, start[ 2 ] + reach * nz };
      const float extents[]{ 0.05f, 8.1f, 0.05f };
      dtPolyRef refs[ 32 ];
      int count = 0;
      const auto status = query.queryPolygons( center, extents, &filter, refs, &count, 32 );
      if( dtStatusFailed( status ) || dtStatusDetail( status, DT_BUFFER_TOO_SMALL ) )
        return false;
      float highest = start[ 1 ] - 16.f;
      bool found = false;
      for( int i = 0; i < count; ++i )
      {
        float h;
        if( dtStatusSucceed( query.getPolyHeight( refs[ i ], center, &h ) ) && h >= highest )
        {
          highest = h;
          found = true;
        }
      }
      if( !found || start[ 1 ] - highest < 0.9f ||
          !ground.getHeight( center[ 0 ], highest, center[ 2 ], floor ) || std::abs( floor - highest ) > 0.5f ||
          !ground.getHeight( start[ 0 ] + nx * 1.1f, highest, start[ 2 ] + nz * 1.1f, floor ) ||
          std::abs( floor - highest ) > 0.6f )
        return false;

      // Sweep feet and torso along the same lip approach and quadratic
      // descent as the crowd. A railing or intervening floor blocks the link.
      for( float lateral : { 0.f, -0.35f, 0.35f } )
      for( float offset : { 0.15f, 1.f, 1.95f, 2.95f } )
      {
        float prev[]{ start[ 0 ] - nz * lateral, start[ 1 ] + offset, start[ 2 ] + nx * lateral };
        for( int step = 0; step <= 5; ++step )
        {
          const float u = step / 5.f;
          const float distance = reach * ( 0.55f + 0.45f * u );
          float next[]{ start[ 0 ] + nx * distance - nz * lateral, start[ 1 ] + offset - ( start[ 1 ] - highest ) * u * u,
                        start[ 2 ] + nz * distance + nx * lateral };
          if( collision.intersectsSegment( prev, next ) )
            return false;
          dtVcopy( prev, next );
        }
      }
      dtVset( end, center[ 0 ], highest, center[ 2 ] );
      return true;
    };

    for( int tileIndex = 0; tileIndex < mesh.getMaxTiles(); ++tileIndex )
    {
      const dtMeshTile* tile = mesh.getTile( tileIndex );
      if( !tile || !tile->header || tile->header->polyCount <= 0 || !tile->polys || !tile->verts )
        continue;

      const dtMeshHeader& header = *tile->header;
      const int tileX = header.x;
      const int tileY = header.y;
      const int layer = header.layer;

      for( int polyIndex = 0; polyIndex < header.polyCount; ++polyIndex )
      {
        const dtPoly& poly = tile->polys[ polyIndex ];
        if( poly.getType() != DT_POLYTYPE_GROUND || !( poly.flags & FLAG_WALK ) || poly.vertCount < 3 )
          continue;

        float centerX = 0.f;
        float centerZ = 0.f;
        for( int i = 0; i < poly.vertCount; ++i )
        {
          const float* v = &tile->verts[ poly.verts[ i ] * 3 ];
          centerX += v[ 0 ];
          centerZ += v[ 2 ];
        }
        centerX /= poly.vertCount;
        centerZ /= poly.vertCount;

        uint32_t linkedEdges = 0;
        if( tile->links )
        {
          for( uint32_t link = poly.firstLink; link != DT_NULL_LINK; link = tile->links[ link ].next )
          {
            const unsigned edge = tile->links[ link ].edge;
            if( edge < DT_VERTS_PER_POLYGON )
              linkedEdges |= 1u << edge;
          }
        }

        for( int edge = 0; edge < poly.vertCount; ++edge )
        {
          if( linkedEdges & ( 1u << edge ) )
            continue;

          const float* a = &tile->verts[ poly.verts[ edge ] * 3 ];
          const float* b = &tile->verts[ poly.verts[ ( edge + 1 ) % poly.vertCount ] * 3 ];
          const float dx = b[ 0 ] - a[ 0 ];
          const float dz = b[ 2 ] - a[ 2 ];
          const float edgeLength = std::sqrt( dx * dx + dz * dz );
          if( edgeLength < 1e-4f )
            continue;

          float nx = dz / edgeLength;
          float nz = -dx / edgeLength;
          const float midX = ( a[ 0 ] + b[ 0 ] ) * 0.5f;
          const float midZ = ( a[ 2 ] + b[ 2 ] ) * 0.5f;
          if( nx * ( midX - centerX ) + nz * ( midZ - centerZ ) < 0.f )
          {
            nx = -nx;
            nz = -nz;
          }

          const int samples = std::max( 1, static_cast< int >( std::ceil( edgeLength / kSampleStep ) ) );
          for( int sample = 0; sample < samples; ++sample )
          {
            const float t = ( sample + 0.5f ) / samples;
            const float sx = a[ 0 ] + dx * t;
            const float sy = a[ 1 ] + ( b[ 1 ] - a[ 1 ] ) * t;
            const float sz = a[ 2 ] + dz * t;
            // Inset the source so boundary vertices belong to this tile.
            const float start[]{ sx - nx * 0.05f, sy, sz - nz * 0.05f };
            float end[ 3 ];
            int tx, ty;
            mesh.calcTileLoc( start, &tx, &ty );
            if( tx != tileX || ty != tileY || !landing( start, nx, nz, end ) )
              continue;
            mesh.calcTileLoc( end, &tx, &ty );
            if( std::abs( tx - tileX ) <= 1 && std::abs( ty - tileY ) <= 1 )
              links.add( tileX, tileY, layer, start, end );
          }
        }
      }
    }
  }
}
