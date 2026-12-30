#include <Common.h>
#include <Logging/Logger.h>

#include <Random/RNGMgr.h>

#include "NavMeshCacheIO.h"
#include "FallLinks.h"
#include "NaviProvider.h"
#include "../../xiv_offline/GroundMesh.h"
#include <algorithm>
#include <limits>

#include <recastnavigation/Detour/Include/DetourNavMesh.h>
#include <recastnavigation/Detour/Include/DetourNavMeshQuery.h>
#include <DetourCommon.h>
#include <recastnavigation/Recast/Include/Recast.h>
#include <filesystem>
#include <fstream>
#include <Service.h>

namespace Sapphire::Common::Navi
{
  struct MeshProcess : public dtTileCacheMeshProcess {
    FallLinks falls;
    void process( struct dtNavMeshCreateParams* params, unsigned char* polyAreas, unsigned short* polyFlags ) override
    {
      for( int i = 0; i < params->polyCount; ++i )
        polyFlags[ i ] = polygonFlags( polyAreas[ i ] );
      falls.apply( *params );
    }
  };
}

Sapphire::Common::Navi::NaviProvider::NaviProvider( const std::string& internalName ) :
  m_naviMesh( nullptr ),
  m_naviMeshQuery( nullptr ),
  m_internalName( internalName )
{
  // Set defaults
  m_polyFindRange[ 0 ] = 20;
  m_polyFindRange[ 1 ] = 20;
  m_polyFindRange[ 2 ] = 20;
}

Sapphire::Common::Navi::NaviProvider::~NaviProvider()
{
  m_pCrowd.reset();
  dtFreeObstacleAvoidanceDebugData( m_vod );
  dtFreeNavMeshQuery( m_naviMeshQuery );
  dtFreeTileCache( m_tileCache );
  dtFreeNavMesh( m_naviMesh );
  delete m_tmproc;
  delete m_tcomp;
  delete m_talloc;
}

bool Sapphire::Common::Navi::NaviProvider::init( const std::string& naviPath )
{
  m_naviPath = naviPath;
  auto meshesFolder = std::filesystem::path( naviPath );
  auto meshFolder = meshesFolder / std::filesystem::path( m_internalName );

  if( std::filesystem::exists( meshFolder ) )
  {
    auto baseMesh = meshFolder / std::filesystem::path( m_internalName + ".nav" );

    if( !loadMesh( baseMesh.string() ) )
      return false;


    m_pCrowd = std::make_unique< dtCrowd >();

    if( !m_pCrowd->init( 1000, 10.f, m_naviMesh ) )
      return false;

    dtObstacleAvoidanceParams params;
    // Use mostly default settings, copy from dtCrowd.
    memcpy(&params, m_pCrowd->getObstacleAvoidanceParams(0), sizeof(dtObstacleAvoidanceParams));

    // Low (11)
    params.velBias = 0.5f;
    params.adaptiveDivs = 5;
    params.adaptiveRings = 2;
    params.adaptiveDepth = 1;
    m_pCrowd->setObstacleAvoidanceParams(0, &params);

    // Medium (22)
    params.velBias = 0.5f;
    params.adaptiveDivs = 5;
    params.adaptiveRings = 2;
    params.adaptiveDepth = 2;
    m_pCrowd->setObstacleAvoidanceParams(1, &params);

    // Good (45)
    params.velBias = 0.5f;
    params.adaptiveDivs = 7;
    params.adaptiveRings = 2;
    params.adaptiveDepth = 3;
    m_pCrowd->setObstacleAvoidanceParams(2, &params);

    // High (66)
    params.velBias = 0.5f;
    params.adaptiveDivs = 7;
    params.adaptiveRings = 3;
    params.adaptiveDepth = 3;

    m_pCrowd->setObstacleAvoidanceParams(3, &params);

    m_vod = dtAllocObstacleAvoidanceDebugData();
    m_vod->init( 2048 );

    configureFilters( *m_pCrowd );
    m_layers.resize( m_pCrowd->getAgentCount() );

    initQuery();

    return true;
  }

  return false;
}

bool Sapphire::Common::Navi::NaviProvider::hasNaviMesh() const
{
  return m_naviMesh != nullptr;
}

void Sapphire::Common::Navi::NaviProvider::initQuery()
{
  if( m_naviMeshQuery )
    dtFreeNavMeshQuery( m_naviMeshQuery );

  m_naviMeshQuery = dtAllocNavMeshQuery();
  m_naviMeshQuery->init( m_naviMesh, 2048 );
}

int32_t Sapphire::Common::Navi::NaviProvider::fixupCorridor( dtPolyRef* path, const int32_t npath, const int32_t maxPath,
                                                            const dtPolyRef* visited, const int32_t nvisited )
{
  int32_t furthestPath = -1;
  int32_t furthestVisited = -1;

  // Find furthest common polygon.
  for( int32_t i = npath - 1; i >= 0; --i )
  {
    bool found = false;
    for( int32_t j = nvisited - 1; j >= 0; --j )
    {
      if( path[ i ] == visited[ j ] )
      {
        furthestPath = i;
        furthestVisited = j;
        found = true;
      }
    }
    if( found )
      break;
  }

  // If no intersection found just return current path. 
  if( furthestPath == -1 || furthestVisited == -1 )
    return npath;

  // Concatenate paths.	

  // Adjust beginning of the buffer to include the visited.
  const int32_t req = nvisited - furthestVisited;
  const int32_t orig = rcMin( furthestPath + 1, npath );
  int32_t size = rcMax( 0, npath - orig );
  if( req + size > maxPath )
    size = maxPath - req;
  if( size )
    memmove( path + req, path + orig, size * sizeof( dtPolyRef ) );

  // Store visited
  for( int32_t i = 0; i < req; ++i )
    path[i] = visited[( nvisited - 1 ) - i];

  return req + size;
}

int32_t Sapphire::Common::Navi::NaviProvider::fixupShortcuts( dtPolyRef* path, int32_t npath, dtNavMeshQuery* navQuery )
{
  if( npath < 3 )
    return npath;

  // Get connected polygons
  const int32_t maxNeis = 16;
  dtPolyRef neis[ maxNeis ];
  int32_t nneis = 0;

  const dtMeshTile* tile = 0;
  const dtPoly* poly = 0;
  if( dtStatusFailed( navQuery->getAttachedNavMesh()->getTileAndPolyByRef( path[ 0 ], &tile, &poly ) ) )
    return npath;

  for( uint32_t k = poly->firstLink; k != DT_NULL_LINK; k = tile->links[ k ].next )
  {
    const dtLink* link = &tile->links[ k ];
    if( link->ref != 0 )
    {
      if( nneis < maxNeis )
        neis[ nneis++ ] = link->ref;
    }
  }

  // If any of the neighbour polygons is within the next few polygons
  // in the path, short cut to that polygon directly.
  const int32_t maxLookAhead = 6;
  int32_t cut = 0;
  for( int32_t i = dtMin( maxLookAhead, npath ) - 1; i > 1 && cut == 0; i-- )
  {
    for( int32_t j = 0; j < nneis; j++ )
    {
      if( path[ i ] == neis[ j ] )
      {
        cut = i;
        break;
      }
    }
  }
  if( cut > 1 )
  {
    int32_t offset = cut - 1;
    npath -= offset;
    for( int32_t i = 1; i < npath; i++ )
      path[ i ] = path[ i + offset ];
  }

  return npath;
}

bool Sapphire::Common::Navi::NaviProvider::inRange( const float* v1, const float* v2, const float r, const float h )
{
  const float dx = v2[ 0 ] - v1[ 0 ];
  const float dy = v2[ 1 ] - v1[ 1 ];
  const float dz = v2[ 2 ] - v1[ 2 ];
  return ( dx * dx + dz * dz ) < r * r && fabsf( dy ) < h;
}

bool Sapphire::Common::Navi::NaviProvider::getSteerTarget( dtNavMeshQuery* navQuery, const float* startPos, const float* endPos,
                                                          const float minTargetDist, const dtPolyRef* path, const int32_t pathSize,
                                                          float* steerPos, unsigned char& steerPosFlag, dtPolyRef& steerPosRef,
                                                          float* outPoints, int32_t* outPointCount )
{
  // Find steer target.
  const int32_t MAX_STEER_POINTS = 3;
  float steerPath[ MAX_STEER_POINTS * 3 ];
  uint8_t steerPathFlags[ MAX_STEER_POINTS ];
  dtPolyRef steerPathPolys[ MAX_STEER_POINTS ];
  int32_t nsteerPath = 0;
  navQuery->findStraightPath( startPos, endPos, path, pathSize,
                              steerPath, steerPathFlags, steerPathPolys, &nsteerPath, MAX_STEER_POINTS );
  if( !nsteerPath )
    return false;

  if( outPoints && outPointCount )
  {
    *outPointCount = nsteerPath;
    for( int32_t i = 0; i < nsteerPath; ++i )
      dtVcopy( &outPoints[ i * 3 ], &steerPath[ i * 3 ] );
  }

  // Find vertex far enough to steer to.
  int32_t ns = 0;
  while( ns < nsteerPath )
  {
    // Stop at Off-Mesh link or when point is further than slop away.
    if( ( steerPathFlags[ ns ] & DT_STRAIGHTPATH_OFFMESH_CONNECTION ) ||
        !inRange( &steerPath[ ns * 3 ], startPos, minTargetDist, 1000.0f ) )
      break;
    ns++;
  }
  // Failed to find good point to steer to.
  if( ns >= nsteerPath )
    return false;

  dtVcopy( steerPos, &steerPath[ ns * 3 ] );
  steerPos[ 1 ] = startPos[ 1 ];
  steerPosFlag = steerPathFlags[ ns ];
  steerPosRef = steerPathPolys[ ns ];

  return true;
}

static float frand()
{
  return ( float ) rand() / (float)RAND_MAX;
}


Sapphire::Common::Vector3
  Sapphire::Common::Navi::NaviProvider::findRandomPositionInCircle( const Sapphire::Common::Vector3& startPos,
                                                                   float maxRadius )
{
  dtStatus status;

  float spos[ 3 ] = { startPos.x, startPos.y, startPos.z };

  float polyPickExt[ 3 ];
  polyPickExt[ 0 ] = 30;
  polyPickExt[ 1 ] = 60;
  polyPickExt[ 2 ] = 30;

  float randomPt[ 3 ];
  float snearest[ 3 ];

  auto filter = queryFilter();

  dtPolyRef startRef;
  dtPolyRef randomRef;

  status = m_naviMeshQuery->findNearestPoly( spos, polyPickExt, &filter, &startRef, snearest );

  if( dtStatusFailed( status ) )
  {
    return {};
  }

  if( !m_naviMesh->isValidPolyRef( startRef ) )
  {
    return {};
  }

  auto& RNGMgr = Common::Service< Common::Random::RNGMgr >::ref();
  auto rng = RNGMgr.getRandGenerator< float >( 0.f, 1.f );
  status = m_naviMeshQuery->findRandomPointAroundCircle( startRef, spos, maxRadius, &filter, frand,
             &randomRef, randomPt );

  if( dtStatusFailed( status ) )
  {
    return {};
  }

  return { randomPt[ 0 ], randomPt[ 1 ], randomPt[ 2 ] };
}



Sapphire::Common::Vector3
  Sapphire::Common::Navi::NaviProvider::findNearestPosition( float x, float z )
{
  dtStatus status;

  float spos[ 3 ] = { x, 50, z };

  float polyPickExt[ 3 ];
  polyPickExt[ 0 ] = 0.1f;
  polyPickExt[ 1 ] = 300;
  polyPickExt[ 2 ] = 0.1f;
  float snearest[ 3 ];

  auto filter = queryFilter();

  dtPolyRef startRef{ 0 };

  status = m_naviMeshQuery->findNearestPoly( spos, polyPickExt, &filter, &startRef, snearest );

  if( dtStatusFailed( status ) || startRef == 0 )
  {
    if( dtStatusFailed( status ) )
      Logger::error( "findNearestPosition: dtStatusFailed for pos {} {}", x, z );

    // Key improvement 3: Try with larger search radius if first attempt fails
    polyPickExt[ 0 ] = 0.1f;
    polyPickExt[ 1 ] = 500.0f;
    polyPickExt[ 2 ] = 0.1f;

    status = m_naviMeshQuery->findNearestPoly( spos, polyPickExt, &filter, &startRef, snearest );

    if( dtStatusFailed( status ) || startRef == 0 )
    {
      if( dtStatusFailed( status ) )
        Logger::error( "findNearestPosition: dtStatusFailed for pos {} {}", x, z );
      return {};
    }
  }


  if( !m_naviMesh->isValidPolyRef( startRef ) )
  {
    Logger::error( "findNearestPosition: Invalid poly ref {} {} {}", startRef, x, z );
    return {};
  }

  bool posOverPoly{ false };

  status = m_naviMeshQuery->closestPointOnPoly( startRef, spos, snearest, &posOverPoly );

  return { snearest[ 0 ], snearest[ 1 ], snearest[ 2 ] };
}

Sapphire::Common::Vector3
Sapphire::Common::Navi::NaviProvider::findNearestPosition( float x, float y, float z )
{
  dtStatus status;

  float spos[ 3 ] = { x, y, z };

  float polyPickExt[ 3 ];
  polyPickExt[ 0 ] = 0.1f;
  polyPickExt[ 1 ] = 0.1f;
  polyPickExt[ 2 ] = 0.1f;
  float snearest[ 3 ];

  auto filter = queryFilter();

  dtPolyRef startRef{ 0 };

  status = m_naviMeshQuery->findNearestPoly( spos, polyPickExt, &filter, &startRef, snearest );

  if( dtStatusFailed( status ) || startRef == 0 )
  {
    if( dtStatusFailed( status ) )
      Logger::error( "findNearestPosition: dtStatusFailed for pos {} {} {}", x, y, z );

    // Key improvement 3: Try with larger search radius if first attempt fails
    polyPickExt[ 0 ] = 10.0f;
    polyPickExt[ 1 ] = 500.0f;
    polyPickExt[ 2 ] = 10.0f;

    status = m_naviMeshQuery->findNearestPoly( spos, polyPickExt, &filter, &startRef, snearest );

    if( dtStatusFailed( status ) || startRef == 0 )
    {
      if( dtStatusFailed( status ) )
        Logger::error( "findNearestPosition: dtStatusFailed for pos {} {} {}", x, y, z );

      return {};
    }
  }


  if( !m_naviMesh->isValidPolyRef( startRef ) )
  {
    Logger::error( "findNearestPosition: Invalid polyref {} {} {} {}", startRef, x, y, z );
    return {};
  }

  bool posOverPoly{ false };

  status = m_naviMeshQuery->closestPointOnPoly( startRef, spos, snearest, &posOverPoly );

  return { snearest[ 0 ], snearest[ 1 ], snearest[ 2 ] };
}

std::vector< Sapphire::Common::Vector3 >
  Sapphire::Common::Navi::NaviProvider::findFollowPath( const Common::Vector3& startPos,
                                                        const Common::Vector3& endPos,
                                                        float radius )
{
  if( !m_naviMesh || !m_naviMeshQuery )
    throw std::runtime_error( "No navimesh loaded" );

  auto resultCoords = std::vector< Common::Vector3 >();

  dtPolyRef startRef = 0, endRef = 0;

  float spos[ 3 ] = { startPos.x, startPos.y, startPos.z };
  float epos[ 3 ] = { endPos.x, endPos.y, endPos.z };

  auto filter = queryFilter();
  // These point lists also drive instantaneous knockback and camera hints.
  // Only crowd agents have a movement state that can execute a fall.
  filter.setExcludeFlags( filter.getExcludeFlags() | FallFlag );

  m_naviMeshQuery->findNearestPoly( spos, m_polyFindRange, &filter, &startRef, 0 );
  m_naviMeshQuery->findNearestPoly( epos, m_polyFindRange, &filter, &endRef, 0 );

  // Couldn't find any close polys to navigate from
  if( !startRef || !endRef )
    return resultCoords;

  dtPolyRef polys[ MAX_POLYS ];
  int32_t numPolys = 0;

  auto status = m_naviMeshQuery->findPath( startRef, endRef, spos, epos, &filter, polys, &numPolys, MAX_POLYS );
  if( dtStatusSucceed( status ) && numPolys && polys[ numPolys - 1 ] == endRef )
  {
    int32_t npolys = numPolys;

    float iterPos[3], targetPos[3];
    m_naviMeshQuery->closestPointOnPoly( startRef, spos, iterPos, 0 );
    m_naviMeshQuery->closestPointOnPoly( polys[ npolys - 1 ], epos, targetPos, 0 );

    //Logger::debug( "IterPos: {0} {1} {2}; TargetPos: {3} {4} {5}",
    //               iterPos[ 0 ], iterPos[ 1 ], iterPos[ 2 ],
    //               targetPos[ 0 ], targetPos[ 1 ], targetPos[ 2 ] );

    // todo: adjust these for the actor radius
    const float STEP_SIZE = radius > 0 ? radius / 2.f : 0.5f;
    const float SLOP = 0.15f;

    int32_t numSmoothPath = 0;
    float smoothPath[ MAX_SMOOTH * 3 ];

    dtVcopy( &smoothPath[ numSmoothPath * 3 ], iterPos );
    numSmoothPath++;

    // Move towards target a small advancement at a time until target reached or
    // when ran out of memory to store the path.
    while( npolys && numSmoothPath < MAX_SMOOTH )
    {
      // Find location to steer towards.
      float steerPos[ 3 ];
      uint8_t steerPosFlag;
      dtPolyRef steerPosRef;

      if( !getSteerTarget( m_naviMeshQuery, iterPos, targetPos, SLOP,
                           polys, npolys, steerPos, steerPosFlag, steerPosRef ) )
        break;

      bool endOfPath = ( steerPosFlag & DT_STRAIGHTPATH_END ) ? true : false;
      bool offMeshConnection = ( steerPosFlag & DT_STRAIGHTPATH_OFFMESH_CONNECTION ) ? true : false;

      // Find movement delta.
      float delta[ 3 ], len;
      dtVsub( delta, steerPos, iterPos );
      len = dtMathSqrtf( dtVdot( delta, delta ) );
      // If the steer target is end of path or off-mesh link, do not move past the location.
      if( ( endOfPath || offMeshConnection ) && len < STEP_SIZE )
        len = 1;
      else
        len = STEP_SIZE / len;
      float moveTgt[ 3 ];
      dtVmad( moveTgt, iterPos, delta, len );

      // Move
      float result[ 3 ];
      dtPolyRef visited[ 16 ];
      int32_t nvisited = 0;
      m_naviMeshQuery->moveAlongSurface( polys[ 0 ], iterPos, moveTgt, &filter,
                                         result, visited, &nvisited, 16 );

      npolys = fixupCorridor( polys, npolys, MAX_POLYS, visited, nvisited );
      npolys = fixupShortcuts( polys, npolys, m_naviMeshQuery );

      float h = 0;
      m_naviMeshQuery->getPolyHeight( polys[0], result, &h );
      result[ 1 ] = h;
      dtVcopy( iterPos, result );

      // Handle end of path and off-mesh links when close enough.
      if( endOfPath && inRange( iterPos, steerPos, SLOP, 1.0f ) )
      {
        // Reached end of path.
        dtVcopy( iterPos, targetPos );
        if( numSmoothPath < MAX_SMOOTH )
        {
          dtVcopy( &smoothPath[ numSmoothPath * 3 ], iterPos );
          numSmoothPath++;
        }
        break;
      }
      else if( offMeshConnection && inRange( iterPos, steerPos, SLOP, 1.0f ) )
      {
        // Reached off-mesh connection.
        float startPos[ 3 ], endPos[ 3 ];

        // Advance the path up to and over the off-mesh connection.
        dtPolyRef prevRef = 0, polyRef = polys[ 0 ];
        int32_t npos = 0;
        while( npos < npolys && polyRef != steerPosRef )
        {
          prevRef = polyRef;
          polyRef = polys[ npos ];
          npos++;
        }
        for( int32_t i = npos; i < npolys; ++i )
          polys[ i - npos ] = polys[ i ];
        npolys -= npos;

        // Handle the connection.
        dtStatus status = m_naviMesh->getOffMeshConnectionPolyEndPoints( prevRef, polyRef, startPos, endPos );
        if( dtStatusSucceed( status ) )
        {
          if( numSmoothPath < MAX_SMOOTH )
          {
            dtVcopy( &smoothPath[ numSmoothPath * 3 ], startPos );
            numSmoothPath++;
            // Hack to make the dotted path not visible during off-mesh connection.
            if( numSmoothPath & 1 )
            {
              dtVcopy( &smoothPath[ numSmoothPath * 3 ], startPos );
              numSmoothPath++;
            }
          }
          // Move position at the other side of the off-mesh link.
          dtVcopy( iterPos, endPos );
          float eh = 0.0f;
          m_naviMeshQuery->getPolyHeight( polys[ 0 ], iterPos, &eh );
          iterPos[ 1 ] = eh;
        }
      }

      // Store results.
      if( numSmoothPath < MAX_SMOOTH )
      {
        dtVcopy( &smoothPath[ numSmoothPath * 3 ], iterPos );
        numSmoothPath++;
      }
    }

    for( int32_t i = 0; i < numSmoothPath * 3; i += 3 )
    {
      resultCoords.emplace_back( Common::Vector3{ smoothPath[ i ], smoothPath[ i + 1 ], smoothPath[ i + 2 ] } );
    }
  }

  return resultCoords;
}

bool Sapphire::Common::Navi::NaviProvider::loadMesh( const std::string& path )
{
  std::ifstream fp( path, std::ios::binary );
  if( !fp.is_open() )
  {
    Logger::error( "Couldn't open navimesh file: {0}", path );
    return false;
  }

  // Read header.
  TileCacheSetHeader header;
  fp.read( reinterpret_cast<char*>( &header ), sizeof( TileCacheSetHeader ) );
  if( !fp || header.magic != TILECACHESET_MAGIC || ( header.version != LegacyMeshVersion && header.version != FallMeshVersion ) )
  {
    return false;
  }

  m_naviMesh = dtAllocNavMesh();
  if( !m_naviMesh )
  {
    return false;
  }
  
  dtStatus status = m_naviMesh->init( &header.meshParams );
  if( dtStatusFailed( status ) )
  {
    return false;
  }

  m_tileCache = dtAllocTileCache();
  if( !m_tileCache )
  {
    return false;
  }
  if( m_talloc )
    delete m_talloc;
  if( m_tcomp )
    delete m_tcomp;
  if( m_tmproc )
    delete m_tmproc;

  m_talloc = new LinearAllocator( 128 * 1024 );
  m_tcomp = new FastLZCompressor();
  m_tmproc = new MeshProcess();
  if( header.version == FallMeshVersion && !m_tmproc->falls.read( fp ) )
    return false;

  status = m_tileCache->init( &header.cacheParams, m_talloc, m_tcomp, m_tmproc );
  if( dtStatusFailed( status ) )
  {
    Logger::error( "dtTileCache::init failed with status {:#x} for zone {}", status, path );
    dtFreeTileCache( m_tileCache );
    m_tileCache = nullptr;
    return false;
  }

  auto resetNavMesh = [ this, &header, &path ]() -> bool
  {
    if( m_naviMesh )
    {
      dtFreeNavMesh( m_naviMesh );
      m_naviMesh = nullptr;
    }

    m_naviMesh = dtAllocNavMesh();
    if( !m_naviMesh )
    {
      Logger::error( "Unable to allocate navmesh while resetting cache load for {0}", path );
      return false;
    }

    dtStatus resetStatus = m_naviMesh->init( &header.meshParams );
    if( dtStatusFailed( resetStatus ) )
    {
      Logger::error( "Unable to reinitialize navmesh while resetting cache load for {0}", path );
      return false;
    }

    return true;
  };

  bool loadedFromCache = false;
  // todo: allow nav cache to be optional from config.ini??? unsure
  const std::filesystem::path navPath( path );
  const std::filesystem::path cachePath = getNavMeshCachePath( navPath );

  if( isNavMeshCacheFresh( navPath, cachePath ) )
  {
    std::string cacheError;
    const bool loaded = loadNavMeshCache( cachePath, m_naviMesh, &cacheError );
    if( loaded && m_tmproc->falls.matches( *m_naviMesh ) )
    {
      loadedFromCache = true;
      Logger::info( "Loaded navmesh from fast-cache for {}", path );
    }
    else
    {
      Logger::warn( "Rejected navmesh cache {}: {}", cachePath.string(), loaded ? "fall link mismatch" : cacheError );
      if( !resetNavMesh() )
      {
        return false;
      }
    }
  }

  const bool rebuildNavMesh = !loadedFromCache;

  // Read tiles.
  for( int i = 0; i < header.numTiles; ++i )
  {
    TileCacheTileHeader tileHeader;
    fp.read( reinterpret_cast<char*>( &tileHeader ), sizeof( tileHeader ) );
    if( !fp )
    {
      return false; // eof or navmesh is porked as hell
    }
    if( !tileHeader.tileRef || tileHeader.dataSize <= 0 )
      return false;

    auto* data = static_cast< unsigned char* >( dtAlloc( tileHeader.dataSize, DT_ALLOC_PERM ) );
    if( !data ) return false;
    memset( data, 0, tileHeader.dataSize );
    fp.read( reinterpret_cast< char* >( data ), tileHeader.dataSize );
    if( !fp )
    {
      dtFree( data );
      return false;
    }

    dtCompressedTileRef tile = 0;
    dtStatus addTileStatus = m_tileCache->addTile( data, tileHeader.dataSize, DT_COMPRESSEDTILE_FREE_DATA, &tile );
    if( dtStatusFailed( addTileStatus ) )
    {
      Logger::error( "[Navmesh] Unable to add tile to cache for {0}", path );
      dtFree( data );
      return false;
    }

    if( rebuildNavMesh && dtStatusFailed( m_tileCache->buildNavMeshTile( tile, m_naviMesh ) ) )
      return false;
  }

  fp.close();

  if( rebuildNavMesh )
  {
    if( !m_tmproc->falls.matches( *m_naviMesh ) )
      return false;
    std::string cacheError;
    if( writeNavMeshCache( cachePath, m_naviMesh, &cacheError ) )
    {
      Logger::info( "Created fast-cache navmesh for {}", path );
    }
    else
    {
      Logger::warn( "Unable to write fast-cache navmesh for {}: {}", path, cacheError );
    }
  }

  return true;
}

bool Sapphire::Common::Navi::NaviProvider::initCrowd( dtCrowd& crowd, int maxAgents, float maxRadius ) const
{
  if( !m_pCrowd || !crowd.init( maxAgents, maxRadius, m_naviMesh ) )
    return false;

  configureFilters( crowd );
  for( int i = 0; i < DT_CROWD_MAX_OBSTAVOIDANCE_PARAMS; ++i )
    crowd.setObstacleAvoidanceParams( i, m_pCrowd->getObstacleAvoidanceParams( i ) );
  return true;
}

int32_t Sapphire::Common::Navi::NaviProvider::addAgent( const Common::Vector3& pos, float radius, float speed, bool ignoreAgentCollision, bool passThroughObstacles )
{
  if( !m_pCrowd )
    return -1;

  dtCrowdAgentParams params{};
  std::memset( &params, 0, sizeof( params ) );
  params.height = 2.f;
  params.maxAcceleration = 40.f;
  params.maxSpeed = speed;
  params.radius = radius;
  params.pathOptimizationRange = speed * 3.0f;
  params.updateFlags = DT_CROWD_ANTICIPATE_TURNS | DT_CROWD_OPTIMIZE_VIS | DT_CROWD_OPTIMIZE_TOPO;

  // Separation is handled below, constrained to each actor's own corridor.
  params.collisionQueryRange = 0.f;
  params.separationWeight = 0.f;
  params.queryFilterType = static_cast< uint8_t >( passThroughObstacles ? CrowdFilterIndex::IgnoreObstacles : CrowdFilterIndex::Default );
  float position[] = { pos.x, pos.y, pos.z };
  // Detour's broad placement search can choose the far side of a wall,
  // another floor, or even an active slot without a valid polygon.
  auto safe = [&]( const float* point ) {
    const float horizontalSq = dtVdist2DSqr( position, point );
    const float vertical = std::abs( point[ 1 ] - position[ 1 ] );
    return horizontalSq <= 9.f && vertical <= 2.f &&
           ( ( horizontalSq <= 0.01f && vertical <= 0.6f ) ||
             visible( pos, { point[ 0 ], point[ 1 ], point[ 2 ] } ) );
  };
  auto id = m_pCrowd->addAgent( position, &params );
  if( id == -1 )
    return -1;
  if( !isAgentNavigable( id ) || !safe( m_pCrowd->getAgent( id )->npos ) )
  {
    m_pCrowd->removeAgent( id );
    // Try the closest visible polygon in a small box around the authored
    // position. Never substitute a point near the target or chase through terrain.
    const float extents[]{ 3.f, 2.f, 3.f };
    dtPolyRef polys[ 64 ];
    int count = 0;
    const auto* filter = m_pCrowd->getFilter( params.queryFilterType );
    if( dtStatusFailed( m_naviMeshQuery->queryPolygons( position, extents, filter, polys, &count, 64 ) ) )
      return -1;

    float best[ 3 ]{};
    float bestSq = std::numeric_limits< float >::max();
    for( int i = 0; i < count; ++i )
    {
      float candidate[ 3 ];
      if( dtStatusFailed( m_naviMeshQuery->closestPointOnPoly( polys[ i ], position, candidate, nullptr ) ) )
        continue;
      const float distanceSq = dtVdistSqr( candidate, position );
      if( distanceSq < bestSq && safe( candidate ) )
      {
        dtVcopy( best, candidate );
        bestSq = distanceSq;
      }
    }
    if( bestSq == std::numeric_limits< float >::max() )
      return -1;
    id = m_pCrowd->addAgent( best, &params );
    if( !isAgentNavigable( id ) || !safe( m_pCrowd->getAgent( id )->npos ) )
    {
      removeAgent( id );
      return -1;
    }
  }

  auto& layer = m_layers[ id ];
  layer = { static_cast< uint32_t >( ignoreAgentCollision ? CrowdAgentLayer::IgnoreAgents : CrowdAgentLayer::Default ),
            static_cast< uint32_t >( ignoreAgentCollision ? CrowdAgentLayer::None : CrowdAgentLayer::Default ) };
  m_pCrowd->getEditableAgent( id )->params.userData = &layer;
  return id;
}

void Sapphire::Common::Navi::NaviProvider::updateAgentParameters( int32_t naviAgentId, float radius, bool isRunning, float speed, bool ignoreAgentCollision, bool passThroughObstacles )
{
  if( !isAgentActive( naviAgentId ) )
    return;

  auto ag = m_pCrowd->getEditableAgent( naviAgentId );
  if( !ag || !ag->active )
    return;
  dtCrowdAgentParams params = ag->params;
  params.height = 2.f;
  params.maxAcceleration = 40.f;
  params.maxSpeed = speed;
  params.radius = radius;
  params.pathOptimizationRange = params.radius * 30.0f;
  params.updateFlags = DT_CROWD_ANTICIPATE_TURNS | DT_CROWD_OPTIMIZE_VIS | DT_CROWD_OPTIMIZE_TOPO;

  auto pLayerData = static_cast< CrowdAgentLayerData* >( params.userData );

  // Separation runs after the crowd update.
  params.collisionQueryRange = 0.0f;
  params.separationWeight = 0.0f;

  if( ignoreAgentCollision )
  {
    pLayerData->m_group = static_cast< uint32_t >( CrowdAgentLayer::IgnoreAgents );
    pLayerData->m_mask = static_cast< uint32_t >( CrowdAgentLayer::None );
  }
  else
  {
    pLayerData->m_group = static_cast< uint32_t >( CrowdAgentLayer::Default );
    pLayerData->m_mask = static_cast< uint32_t >( CrowdAgentLayer::Default );
  }

  if( passThroughObstacles )
  {
    params.queryFilterType = static_cast< uint8_t >( CrowdFilterIndex::IgnoreObstacles );
  }
  else
  {
    params.queryFilterType = static_cast< uint8_t >( CrowdFilterIndex::Default );
  }

  m_pCrowd->updateAgentParameters( naviAgentId, &params );

  if( ag->targetState == DT_CROWDAGENT_TARGET_VALID )
    setMoveTarget( naviAgentId, { ag->targetPos[ 0 ], ag->targetPos[ 1 ], ag->targetPos[ 2 ] } );
}

void Sapphire::Common::Navi::NaviProvider::update( float timeInSeconds )
{
  dtCrowdAgentDebugInfo info{};
  info.idx = -1;
  info.vod = m_vod;

  if( !flushTiles() )
    return;
  for( int i = 0; i < m_pCrowd->getAgentCount(); ++i )
    m_layers[ i ].wasFalling = isFalling( i );
  m_pCrowd->update( timeInSeconds, &info );

  // Sweep on X, then reject separate floors before resolving overlaps in XZ.
  std::vector< dtCrowdAgent* > active;
  float largest = 0.f;
  for( int i = 0; i < m_pCrowd->getAgentCount(); ++i )
  {
    auto* a = m_pCrowd->getEditableAgent( i );
    if( !a || !a->active || a->state != DT_CROWDAGENT_STATE_WALKING || m_layers[ i ].wasFalling || !m_layers[ i ].m_mask )
      continue;
    largest = std::max( largest, a->params.radius );
    active.push_back( a );
  }
  std::stable_sort( active.begin(), active.end(), []( const auto* a, const auto* b ) { return a->npos[ 0 ] < b->npos[ 0 ]; } );
  auto push = [ this ]( dtCrowdAgent& actor, const float* normal, float delta ) {
    float point[ 3 ];
    dtVmad( point, actor.npos, normal, delta );
    const auto* filter = m_pCrowd->getFilter( actor.params.queryFilterType );
    if( actor.corridor.movePosition( point, m_naviMeshQuery, filter ) )
      dtVcopy( actor.npos, actor.corridor.getPos() );
  };
  for( size_t i = 0; i < active.size(); ++i )
  {
    auto& a = *active[ i ];
    for( size_t j = i + 1; j < active.size(); ++j )
    {
      auto& b = *active[ j ];
      if( b.npos[ 0 ] - a.npos[ 0 ] > a.params.radius + largest )
        break;
      if( std::abs( a.npos[ 1 ] - b.npos[ 1 ] ) >= std::min( a.params.height, b.params.height ) )
        continue;
      const auto& left = *static_cast< CrowdAgentLayerData* >( a.params.userData );
      const auto& right = *static_cast< CrowdAgentLayerData* >( b.params.userData );
      if( !( left.m_mask & right.m_group ) || !( right.m_mask & left.m_group ) )
        continue;
      const float minDist = a.params.radius + b.params.radius;
      const float dist = dtVdist2D( a.npos, b.npos );
      if( dist >= minDist )
        continue;
      float normal[]{ 1.f, 0.f, 0.f };
      if( dist > 0.0001f )
      {
        normal[ 0 ] = ( a.npos[ 0 ] - b.npos[ 0 ] ) / dist;
        normal[ 2 ] = ( a.npos[ 2 ] - b.npos[ 2 ] ) / dist;
      }
      push( a, normal, ( minDist - dist ) * 0.5f );
      push( b, normal, ( dist - minDist ) * 0.5f );
    }
  }
}

void Sapphire::Common::Navi::NaviProvider::removeAgent( int32_t naviAgentId )
{
  if( naviAgentId == -1 )
    return;

  if( isAgentActive( naviAgentId ) )
    m_pCrowd->removeAgent( naviAgentId );
}

void Sapphire::Common::Navi::NaviProvider::calcVel( float* vel, const float* pos, const float* tgt, const float speed )
{
  dtVsub( vel, tgt, pos );
  vel[ 1 ] = 0.0;
  dtVnormalize( vel );
  dtVscale( vel, vel, speed );
}

void Sapphire::Common::Navi::NaviProvider::resetMoveTarget( int32_t naviAgentId )
{
  if( isAgentActive( naviAgentId ) )
    m_pCrowd->resetMoveTarget( naviAgentId );
}

void Sapphire::Common::Navi::NaviProvider::setMoveTarget( int32_t naviAgentId,
                                                         const Sapphire::Common::Vector3& endPos )
{
  // Finish a committed descent before steering again.
  if( !isAgentActive( naviAgentId ) || isFalling( naviAgentId ) )
    return;
  const auto* agent = m_pCrowd->getAgent( naviAgentId );
  const auto* filter = m_pCrowd->getFilter( agent->params.queryFilterType );
  float p[]{ endPos.x, endPos.y, endPos.z }, nearest[ 3 ];
  dtPolyRef ref = 0;
  auto status = m_naviMeshQuery->findNearestPoly( p, m_pCrowd->getQueryExtents(), filter, &ref, nearest );
  if( dtStatusFailed( status ) || !ref )
    return;
  m_pCrowd->requestMoveTarget( naviAgentId, ref, nearest );
}

Sapphire::Common::Vector3 Sapphire::Common::Navi::NaviProvider::getAgentPos( int32_t naviAgentId )
{
  const dtCrowdAgent* ag = isAgentActive( naviAgentId ) ? m_pCrowd->getAgent( naviAgentId ) : nullptr;
  if( !ag )
    return { 0.f, 0.f, 0.f };
  return { ag->npos[ 0 ], ag->npos[ 1 ], ag->npos[ 2 ] };
}

float Sapphire::Common::Navi::NaviProvider::getAgentSpeed( int32_t naviAgentId )
{
  if( !isAgentActive( naviAgentId ) )
    return 0.f;
  const auto* ag = m_pCrowd->getAgent( naviAgentId );

  // Get current velocity vector
  const float* vel = ag->vel;

  // Calculate speed (magnitude of velocity vector)
  float currentSpeed = sqrtf(vel[0] * vel[0] + vel[2] * vel[2]); // 2D speed (XZ plane)

  return currentSpeed;
}

bool Sapphire::Common::Navi::NaviProvider::isFalling( int32_t id ) const
{
  return isAgentActive( id ) && m_pCrowd->getAgent( id )->state == DT_CROWDAGENT_STATE_OFFMESH;
}

bool Sapphire::Common::Navi::NaviProvider::isAgentActive( int32_t naviAgentId ) const
{
  if( !m_pCrowd || naviAgentId < 0 || naviAgentId >= m_pCrowd->getAgentCount() )
    return false;
  const dtCrowdAgent* ag = m_pCrowd->getAgent( naviAgentId );
  return ag && ag->active;

}

bool Sapphire::Common::Navi::NaviProvider::isAgentNavigable( int32_t naviAgentId ) const
{
  if( !isAgentActive( naviAgentId ) )
    return false;
  const dtCrowdAgent* ag = m_pCrowd->getAgent( naviAgentId );
  return ag && ag->state != DT_CROWDAGENT_STATE_INVALID;
}

bool Sapphire::Common::Navi::NaviProvider::hasTargetState( int32_t naviAgentId ) const
{
  return isAgentActive( naviAgentId ) && m_pCrowd->getAgent( naviAgentId )->targetState != DT_CROWDAGENT_TARGET_NONE;
}

int32_t Sapphire::Common::Navi::NaviProvider::updateAgentPosition( int32_t naviAgentId, const Common::Vector3& pos, float radius, float speed, bool ignoreAgentCollision, bool ignoreObstacles )
{
  resetMoveTarget( naviAgentId );
  removeAgent( naviAgentId );
  auto newIndex = addAgent( pos, radius, speed, ignoreAgentCollision, ignoreObstacles );
  return newIndex;
}

void Sapphire::Common::Navi::NaviProvider::addAgentUpdateFlag( int32_t naviAgentId, uint8_t flags )
{
  auto ag = m_pCrowd->getEditableAgent( naviAgentId );

  if( !ag )
    return;

  ag->params.updateFlags |= flags;
}

void Sapphire::Common::Navi::NaviProvider::removeAgentUpdateFlag( int32_t naviAgentId, uint8_t flags )
{
  auto ag = m_pCrowd->getEditableAgent( naviAgentId );

  if( !ag )
    return;

  ag->params.updateFlags &= ~flags;
}

namespace Sapphire::Common::Navi
{
  bool NaviProvider::flushTiles()
  {
    if( !m_pendingChanges )
      return true;
    bool done = false;
    while( !done )
    {
      const auto status = m_tileCache->update( 0.f, m_naviMesh, &done );
      if( dtStatusFailed( status ) )
      {
        Logger::error( "[Navmesh] Tile rebuild failed in {} ({:#x})", m_internalName, status );
        return false;
      }
    }
    // A gate may cross the drop without touching either walkable floor.
    // Re-evaluate the traversal after Detour has replaced all affected tiles.
    m_tmproc->falls.visit( *m_naviMesh, [&]( dtPolyRef ref, const float* p ) {
      unsigned short flags = FLAG_WALK | FallFlag;
      const Vector3 start{ p[ 0 ], p[ 1 ], p[ 2 ] }, end{ p[ 3 ], p[ 4 ], p[ 5 ] };
      const Vector3 lip{ p[ 0 ] + 0.55f * ( p[ 3 ] - p[ 0 ] ), p[ 1 ], p[ 2 ] + 0.55f * ( p[ 5 ] - p[ 2 ] ) };
      for( const auto& [ id, v ] : m_volumes )
      {
        const auto mask = polygonFlags( static_cast< unsigned char >( v.kind ) ) & MovementBlockers;
        if( !mask )
          continue;
        bool blocked = v.intersects( start, lip );
        auto previous = lip;
        for( int step = 1; !blocked && step <= 5; ++step )
        {
          const float u = step / 5.f;
          const Vector3 next{ lip.x + u * ( end.x - lip.x ), lip.y + u * u * ( end.y - lip.y ),
                              lip.z + u * ( end.z - lip.z ) };
          blocked = v.intersects( previous, next );
          previous = next;
        }
        if( blocked )
          flags |= mask;
      }
      m_naviMesh->setPolyFlags( ref, flags );
    } );
    m_pendingChanges = 0;
    ++m_revision;
    return true;
  }

  bool NaviProvider::changeVolume( dtObstacleRef& ref, const Volume& v, bool enabled )
  {
    if( !enabled && !ref )
      return true;
    if( !m_tileCache )
      return false;
    if( ref )
    {
      const auto it = m_volumes.find( ref );
      if( it == m_volumes.end() )
        return false;
      const auto& old = it->second;
      if( enabled && old.center.x == v.center.x && old.center.y == v.center.y && old.center.z == v.center.z &&
          old.half.x == v.half.x && old.half.y == v.half.y && old.half.z == v.half.z &&
          old.rotation == v.rotation && old.kind == v.kind && old.owner == v.owner && old.cylinder == v.cylinder )
        return true;
    }

    dtObstacleRef next = 0;
    auto submit = [&]( auto operation ) {
      // Detour queues at most 64 tile rebuilds. One obstacle can touch 32 tiles.
      if( m_pendingChanges >= 2 && !flushTiles() )
        return false;
      auto status = operation();
      if( dtStatusFailed( status ) && m_pendingChanges && flushTiles() )
        status = operation();
      if( dtStatusFailed( status ) )
      {
        Logger::error( "[Navmesh] Obstacle request failed in {} ({:#x})", m_internalName, status );
        return false;
      }
      ++m_pendingChanges;
      return true;
    };
    if( enabled )
    {
      const auto area = static_cast< unsigned char >( v.kind );
      float p[] = { v.center.x, v.center.y - ( v.cylinder ? v.half.y : 0.f ), v.center.z };
      float h[] = { v.half.x, v.half.y, v.half.z };
      if( h[ 0 ] <= 0.f || h[ 1 ] <= 0.f || h[ 2 ] <= 0.f ||
          !submit( [&] { return v.cylinder ? m_tileCache->addObstacle( p, h[ 0 ], h[ 1 ] * 2.f, &next, area ) :
                                             m_tileCache->addBoxObstacle( p, h, v.rotation, &next, area ); } ) )
        return false;
    }
    if( ref && !submit( [&] { return m_tileCache->removeObstacle( ref ); } ) )
    {
      if( next )
        submit( [&] { return m_tileCache->removeObstacle( next ); } );
      return false;
    }
    m_volumes.erase( ref );
    ref = next;
    if( enabled )
      m_volumes.emplace( ref, v );
    return true;
  }

  bool NaviProvider::toggleBox( dtObstacleRef& ref, const Vector3& pos, const Vector3& half,
                                float rot, bool enabled, Surface kind, uint32_t owner )
  {
    const float minimum = m_tileCache ? m_tileCache->getParams()->cs * 2.f : 0.f;
    return changeVolume( ref, { pos, { dtMax( half.x, minimum ), half.y, dtMax( half.z, minimum ) },
                                rot, kind, owner, false }, enabled );
  }

  bool NaviProvider::toggleObstacle( dtObstacleRef& ref, const Vector3& base, float radius, float height,
                                     bool enabled, Surface kind, uint32_t owner )
  {
    return changeVolume( ref, { { base.x, base.y + height * 0.5f, base.z }, { radius, height * 0.5f, radius },
                                0.f, kind, owner, true }, enabled );
  }

  bool NaviProvider::Volume::intersects( const Vector3& a, const Vector3& b ) const
  {
    float lo = 0.f, hi = 1.f;
    auto clip = [&]( float p, float d, float h ) {
      if( std::abs( d ) < 1e-6f )
        return std::abs( p ) <= h;
      const float t1 = ( -h - p ) / d, t2 = ( h - p ) / d;
      lo = dtMax( lo, dtMin( t1, t2 ) );
      hi = dtMin( hi, dtMax( t1, t2 ) );
      return lo <= hi;
    };
    if( !clip( a.y - center.y, b.y - a.y, half.y ) )
      return false;
    const float x = a.x - center.x, z = a.z - center.z, dx = b.x - a.x, dz = b.z - a.z;
    if( cylinder )
    {
      const float len = dx * dx + dz * dz;
      const float t = len > 1e-8f ? dtClamp( -( dx * x + dz * z ) / len, lo, hi ) : lo;
      return dtSqr( x + t * dx ) + dtSqr( z + t * dz ) <= half.x * half.x;
    }
    const float c = std::cos( rotation ), s = std::sin( rotation );
    return clip( c * x - s * z, c * dx - s * dz, half.x ) &&
           clip( s * x + c * z, s * dx + c * dz, half.z );
  }

  bool NaviProvider::blocksSight( const Vector3& from, const Vector3& to, uint32_t exempt ) const
  {
    for( const auto& [ref, v] : m_volumes )
      if( ( !exempt || v.owner != exempt ) && ( polygonFlags( static_cast< unsigned char >( v.kind ) ) & BlockSight ) &&
          v.intersects( from, to ) )
        return true;
    return false;
  }

  bool NaviProvider::visible( const Vector3& from, const Vector3& to, uint32_t exempt ) const
  {
    const Vector3 a{ from.x, from.y + 1.2f, from.z }, b{ to.x, to.y + 1.2f, to.z };
    if( blocksSight( a, b, exempt ) )
      return false;
    // Most loaded territories never see combat. Load collision faces only on
    // demand and share immutable geometry between simultaneous instances.
    std::call_once( m_visibilityOnce, [this] {
      const auto path = std::filesystem::path( m_naviPath ) / m_internalName / ( m_internalName + ".visibility" );
      std::error_code ec;
      if( !std::filesystem::exists( path, ec ) )
        return;
      static std::mutex guard;
      static std::unordered_map< std::string, std::weak_ptr< const GroundMesh > > cache;
      std::lock_guard< std::mutex > lock( guard );
      auto& entry = cache[ path.string() ];
      m_visibility = entry.lock();
      if( !m_visibility )
      {
        auto mesh = std::make_shared< GroundMesh >();
        if( mesh->load( path ) )
          entry = m_visibility = mesh;
        else
          Logger::warn( "[Navmesh] Invalid visibility mesh for {}", m_internalName );
      }
    } );
    if( m_visibility )
    {
      const float p[]{ a.x, a.y, a.z }, q[]{ b.x, b.y, b.z };
      return !m_visibility->intersectsSegment( p, q );
    }
    // Legacy meshes lack wall triangles. Only infer static occlusion for two
    // points on the mesh. Dynamic objects have already been checked exactly.
    if( !m_naviMeshQuery )
      return true;
    auto filter = queryFilter( Query::IgnoreObstacles );
    for( auto pos : { from, to } )
    {
      float p[]{ pos.x, pos.y, pos.z }, ext[]{ 0.05f, 1.f, 0.05f }, nearest[ 3 ];
      dtPolyRef ref{};
      if( dtStatusFailed( m_naviMeshQuery->findNearestPoly( p, ext, &filter, &ref, nearest ) ) ||
          !ref || dtVdist2DSqr( p, nearest ) > 0.0001f || std::abs( nearest[ 1 ] - p[ 1 ] ) > 1.f )
        return true;
    }
    return hasLineOfSight( from, to, true );
  }
}

bool Sapphire::Common::Navi::NaviProvider::hasLineOfSight( const Common::Vector3& startPos, const Common::Vector3& endPos, bool ignoreObstacles ) const
{
  if( m_naviMeshQuery == nullptr )
  {
    Logger::error( "[Navmesh] hasLineOfSight: m_naviMeshQuery is null" );
    return false;
  }

  auto filter = queryFilter( ignoreObstacles ? Query::IgnoreObstacles : Query::Sight );
  dtPolyRef startRef{ 0 }, endRef{ 0 };
  float startNearest[ 3 ], endNearest[ 3 ];
  float extents[ 3 ] = { 1.f, 2.f, 1.f };
  float fstartPos[ 3 ] = { startPos.x, startPos.y, startPos.z };
  float fendPos[ 3 ] = { endPos.x, endPos.y, endPos.z };


  if( dtStatusFailed( m_naviMeshQuery->findNearestPoly( fstartPos, extents, &filter, &startRef, startNearest ) ) || !startRef ||
      dtStatusFailed( m_naviMeshQuery->findNearestPoly( fendPos, extents, &filter, &endRef, endNearest ) ) || !endRef )
    return false;

  if( dtVdist2DSqr( fstartPos, startNearest ) > 0.0001f )
    return false;

  dtPolyRef path[ MAX_POLYS ];
  dtRaycastHit navHit{ 0 };
  navHit.path = path;
  navHit.maxPath = MAX_POLYS;
  auto status = m_naviMeshQuery->raycast( startRef, fstartPos, fendPos, &filter, 0, &navHit );

  if( dtStatusFailed( status ) || dtStatusDetail( status, DT_BUFFER_TOO_SMALL | DT_PARTIAL_RESULT ) ||
      navHit.t <= 1.0f || navHit.pathCount == 0 )
    return false;

  float endHeight;
  return dtStatusSucceed( m_naviMeshQuery->getPolyHeight( path[ navHit.pathCount - 1 ], fendPos, &endHeight ) ) &&
         std::abs( endHeight - endNearest[ 1 ] ) < 0.1f;
}

bool Sapphire::Common::Navi::NaviProvider::isPointReachable( const Common::Vector3& startPos, const Common::Vector3& endPos, bool passThroughObstacles )
{
  if( !m_naviMeshQuery )
  {
    Logger::error( "[Navmesh] isPointReachable: m_naviMeshQuery is null" );
    return false;
  }

  float fstartPos[ 3 ] = { startPos.x, startPos.y, startPos.z };
  float fendPos[ 3 ] = { endPos.x, endPos.y, endPos.z };

  dtPolyRef startRef{ 0 }, endRef{ 0 };
  float startNearest[ 3 ], endNearest[ 3 ];
  auto filter = queryFilter( passThroughObstacles ? Query::IgnoreObstacles : Query::Walk );
  float extents[ 3 ] = { 1.f, 2.f, 1.f };

  if( dtStatusFailed( m_naviMeshQuery->findNearestPoly( fstartPos, extents, &filter, &startRef, startNearest ) ) || !startRef ||
      dtStatusFailed( m_naviMeshQuery->findNearestPoly( fendPos, extents, &filter, &endRef, endNearest ) ) || !endRef )
    return false;

  if( startRef == endRef )
    return true;
  dtPolyRef corridor[ MAX_SMOOTH ];
  int count = 0;
  auto status = m_naviMeshQuery->findPath( startRef, endRef, startNearest, endNearest, &filter, corridor, &count, MAX_SMOOTH );
  return dtStatusSucceed( status ) && !dtStatusDetail( status, DT_PARTIAL_RESULT | DT_BUFFER_TOO_SMALL ) &&
         count > 0 && corridor[ count - 1 ] == endRef;
}
