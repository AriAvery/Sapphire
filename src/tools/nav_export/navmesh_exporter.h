#ifndef NAVMESH_EXPORTER_H
#define NAVMESH_EXPORTER_H

#include <iostream>
#include <cstdint>
#include <fstream>
#include <string>
#include <memory>

#include <chrono>

#include "exporter.h"
#include "obj_exporter.h"
#include "nav/TiledNavmeshGenerator.h"
#include "xiv_offline/GroundMesh.h"
#include <Navi/NavMeshCacheIO.h>

#include <filesystem>
#include <utility>


namespace fs = std::filesystem;

class NavmeshExporter
{
public:
  static bool verify( const fs::path& directory )
  {
    using namespace Sapphire::Common::Navi;
    const auto name = directory.filename().string();
    const auto path = directory / ( name + ".nav" );
    std::ifstream input( path, std::ios::binary );
    TileCacheSetHeader header{};
    input.read( reinterpret_cast< char* >( &header ), sizeof( header ) );
    if( !input || header.magic != TILECACHESET_MAGIC || header.version != TILECACHESET_VERSION ||
        header.numTiles <= 0 || header.numTiles > header.cacheParams.maxTiles )
      return false;
    FallLinks falls;
    if( !falls.read( input ) )
      return false;
    const auto size = fs::file_size( path );
    for( int i = 0; i < header.numTiles; ++i )
    {
      TileCacheTileHeader tile{};
      input.read( reinterpret_cast< char* >( &tile ), sizeof( tile ) );
      if( !input || tile.dataSize <= 0 )
        return false;
      input.seekg( tile.dataSize, std::ios::cur );
      if( !input || static_cast< uintmax_t >( input.tellg() ) > size )
        return false;
    }

    dtNavMesh mesh;
    GroundMesh ground;
    const auto cache = getNavMeshCachePath( path );
    if( dtStatusFailed( mesh.init( &header.meshParams ) ) || !isNavMeshCacheFresh( path, cache ) ||
        !loadNavMeshCache( cache, &mesh, nullptr ) || !falls.matches( mesh ) || !ground.load( directory / ( name + ".ground" ) ) )
      return false;
    const auto sight = directory / ( name + ".visibility" );
    GroundMesh visibility;
    if( fs::exists( sight ) && !visibility.load( sight ) )
      return false;

    const auto& nav = std::as_const( mesh );
    int samples = 0;
    int hits = 0;
    for( int i = 0; i < nav.getMaxTiles(); ++i )
    {
      const auto* tile = nav.getTile( i );
      if( !tile || !tile->header )
        continue;
      for( int j = 0; j < tile->header->polyCount; ++j )
      {
        const auto& poly = tile->polys[ j ];
        if( !poly.flags || poly.getType() != DT_POLYTYPE_GROUND )
          continue;
        float center[ 3 ];
        dtCalcPolyCenter( center, poly.verts, poly.vertCount, tile->verts );
        float height = 0.f;
        if( ground.getHeight( center[ 0 ], center[ 1 ], center[ 2 ], height ) )
          ++hits;
        ++samples;
      }
    }
    std::cout << name << '\t' << samples << '\t' << hits << '\n';
    return hits > 0;
  }

  static void exportZone( const ExportedZone& zone, int jobs )
  {
    auto start = std::chrono::high_resolution_clock::now();

    static auto exportPath = std::filesystem::current_path() / "navi";

    auto objPath = exportPath / zone.name / ( zone.name + ".obj" );

    std::error_code e;
    if( !fs::exists( objPath, e ) )
      ObjExporter::exportZone( zone );

    TiledNavmeshGenerator gen;

    if( !gen.init( objPath.string(), jobs ) )
    {
      printf( "[Navmesh] failed to init TiledNavmeshGenerator for file '%s'\n", zone.name.c_str() );
      return;
    }

    if( !gen.buildTiledCache() )
    {
      printf( "[Navmesh] Failed to build navmesh for '%s'\n", zone.name.c_str() );
      return;
    }

    gen.saveNavmesh( zone.name );


    auto end = std::chrono::high_resolution_clock::now();
    printf( "[Navmesh] Finished exporting %s in %lld ms\n", zone.name.c_str(),
            std::chrono::duration_cast< std::chrono::milliseconds >( end - start ).count() );
  }
};
#endif // !OBJ_EXPORTER_H
