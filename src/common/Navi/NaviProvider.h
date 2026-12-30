#pragma once

#include <Common.h>
#include "NavPolicy.h"
#include <mutex>
#include <unordered_map>
#include "recastnavigation/Detour/Include/DetourNavMesh.h"
#include "recastnavigation/Detour/Include/DetourNavMeshQuery.h"
#include "recastnavigation/Detour/Include/DetourNavMeshBuilder.h"
#include "recastnavigation/DetourCrowd/Include/DetourCrowd.h"
#include "recastnavigation/DetourTileCache/Include/DetourTileCache.h"
#include "recastnavigation/DetourTileCache/Include/DetourTileCacheBuilder.h"
#include "recastnavigation/Recast/Include/Recast.h"

#include "FastLZ/fastlz.h"

namespace Sapphire::Common::Navi
{
  class GroundMesh;
  const int32_t MAX_POLYS = 512;
  const int32_t MAX_SMOOTH = 2048;


  enum class CrowdAgentLayer : uint32_t
  {
    None,
    Default,
    IgnoreAgents
  };

  struct CrowdAgentLayerData
  {
    uint32_t m_group;
    uint32_t m_mask;
    bool wasFalling = false;
  };

  /** 1. Memory Allocator for Tile Cache **/
  struct LinearAllocator : public dtTileCacheAlloc {
    unsigned char* buffer;
    size_t capacity, top;
    LinearAllocator( size_t cap ) : capacity( cap ), top( 0 ) { buffer = new unsigned char[ cap ]; }
    ~LinearAllocator() { delete[] buffer; }
    void reset() override { top = 0; }
    void* alloc( const size_t size ) override
    {
      if( top + size > capacity ) return nullptr;
      unsigned char* mem = &buffer[ top ];
      top += size;
      return mem;
    }
    void free( void* ) override {}
  };

  /** 2. FastLZ Compressor for Tiles **/
  struct FastLZCompressor : public dtTileCacheCompressor {
    ~FastLZCompressor() {}
    int maxCompressedSize( const int bufferSize ) override { return ( int ) ( bufferSize * 1.05f ); }
    dtStatus compress( const unsigned char* buffer, const int bufferSize,
                       unsigned char* compressed, const int, int* compressedSize ) override
    {
      *compressedSize = fastlz_compress( buffer, bufferSize, compressed );
      return DT_SUCCESS;
    }
    dtStatus decompress( const unsigned char* compressed, const int compressedSize,
                         unsigned char* buffer, const int maxBufferSize, int* bufferSize ) override
    {
      *bufferSize = fastlz_decompress( compressed, compressedSize, buffer, maxBufferSize );
      return *bufferSize < 0 ? DT_FAILURE : DT_SUCCESS;
    }
  };

  struct MeshProcess;

  class NaviProvider
  {

    struct TileCacheSetHeader
    {
      int magic;
      int version;
      int numTiles;
      dtNavMeshParams meshParams;
      dtTileCacheParams cacheParams;
    };

    struct TileCacheData {
      unsigned char* data;
      int dataSize;
    };

    struct TileCacheTileHeader {
      dtCompressedTileRef tileRef;
      int dataSize;
    };

    static const int EXPECTED_LAYERS_PER_TILE = 4;
    static const int MAX_LAYERS = 32;

    static const int TILECACHESET_MAGIC = 'T' << 24 | 'S' << 16 | 'E' << 8 | 'T';//'TSET';
    static const int LegacyMeshVersion = 1;

  public:
    explicit NaviProvider( const std::string& internalName );
    ~NaviProvider();

    bool init( const std::string& naviPath );
    bool loadMesh( const std::string& path );
    void initQuery();

    void toDetourPos( const Common::Vector3& position, float* out );
    Common::Vector3 toGamePos( float* pos );

    std::vector< Common::Vector3 > findFollowPath( const Common::Vector3& startPos,
                                                              const Common::Vector3& endPos, float radius = 1.f );
    Common::Vector3 findRandomPositionInCircle( const Common::Vector3& startPos,
                                                           float maxRadius );

    Common::Vector3 findNearestPosition( float x, float z );

    Common::Vector3 findNearestPosition( float x, float y, float z );

    bool hasNaviMesh() const;

    int32_t addAgent( const Common::Vector3& pos, float radius, float speed = 1.0f, bool ignoreAgentCollision = false, bool passThroughObstacles = false );

    void removeAgent( int32_t naviAgentId );

    void update( float timeInSeconds );

    static void calcVel( float* vel, const float* pos, const float* tgt, const float speed );

    void setMoveTarget( int32_t naviAgentId, const Common::Vector3& endPos );
    void resetMoveTarget( int32_t naviAgentId );

    Common::Vector3 getAgentPos( int32_t naviAgentId );
    float getAgentSpeed( int32_t naviAgentId );

    bool isFalling( int32_t id ) const;
    bool justLanded( int32_t id ) const
    {
      return isAgentActive( id ) && m_layers[ id ].wasFalling && !isFalling( id );
    }
    bool isAgentActive( int32_t naviAgentId ) const;
    bool isAgentNavigable( int32_t naviAgentId ) const;
    bool hasTargetState( int32_t naviAgentId ) const;

    int32_t updateAgentPosition( int32_t naviAgentId, const Common::Vector3& pos, float radius, float speed, bool ignoreAgentCollision = false, bool passThroughObstacles = false );

    void addAgentUpdateFlag( int32_t naviAgentId, uint8_t flags );
    void removeAgentUpdateFlag( int32_t naviAgentId, uint8_t flags );

    void updateAgentParameters( int32_t naviAgentId, float radius, bool isRunning, float speed, bool ignoreAgentCollision = false, bool passThroughObstacles = false );
    const dtNavMesh* getNavMesh() const { return m_naviMesh; }
    bool initCrowd( dtCrowd& crowd, int maxAgents, float maxRadius ) const;
    const dtTileCache* getTileCache() const { return m_tileCache; }

    std::string getNaviPath() const { return m_naviPath; }
    const std::string& getInternalName() const { return m_internalName; }

    // Boxes use a center and half extents. Cylinders use a base position and full height.
    bool toggleBox( dtObstacleRef& ref, const Common::Vector3& pos, const Common::Vector3& halfExtents,
                    float rot, bool enabled, Surface kind = Surface::Door, uint32_t owner = 0 );
    bool toggleObstacle( dtObstacleRef& ref, const Common::Vector3& pos, float radius, float height,
                         bool enabled, Surface kind = Surface::Obstacle, uint32_t owner = 0 );
    uint64_t revision() const { return m_revision; }
    bool blocksSight( const Common::Vector3& from, const Common::Vector3& to, uint32_t exempt = 0 ) const;
    bool visible( const Common::Vector3& from, const Common::Vector3& to, uint32_t exempt = 0 ) const;
    bool hasLineOfSight( const Common::Vector3& startPos, const Common::Vector3& endPos, bool ignoreObstacles = false ) const;

    bool isPointReachable( const Common::Vector3& startPos, const Common::Vector3& endPos, bool passThroughObstacles = false );

  protected:
    std::string m_internalName;
    std::string m_naviPath;

    dtNavMesh* m_naviMesh{ nullptr };
    dtTileCache* m_tileCache{ nullptr };
    LinearAllocator* m_talloc{ nullptr };
    FastLZCompressor* m_tcomp{ nullptr };
    MeshProcess* m_tmproc{ nullptr };

    dtNavMeshQuery* m_naviMeshQuery{ nullptr };
    dtObstacleAvoidanceDebugData* m_vod{ nullptr };
    std::unique_ptr< dtCrowd > m_pCrowd;

    float m_polyFindRange[ 3 ];

  private:
    struct Volume
    {
      Common::Vector3 center, half;
      float rotation;
      Surface kind;
      uint32_t owner;
      bool cylinder;

      bool intersects( const Common::Vector3& from, const Common::Vector3& to ) const;
    };
    bool changeVolume( dtObstacleRef& ref, const Volume& volume, bool enabled );
    bool flushTiles();
    mutable std::once_flag m_visibilityOnce;
    mutable std::shared_ptr< const GroundMesh > m_visibility;
    unsigned int m_pendingChanges{ 0 };
    uint64_t m_revision{ 0 };
    std::unordered_map< dtObstacleRef, Volume > m_volumes;
    std::vector< CrowdAgentLayerData > m_layers;
    int32_t fixupCorridor( dtPolyRef* path, int32_t npath, int32_t maxPath, const dtPolyRef* visited, int32_t nvisited );
    int32_t fixupShortcuts( dtPolyRef* path, int32_t npath, dtNavMeshQuery* navQuery );
    inline bool inRange( const float* v1, const float* v2, const float r, const float h );
    bool getSteerTarget( dtNavMeshQuery* navQuery, const float* startPos, const float* endPos, const float minTargetDist,
		                     const dtPolyRef* path, const int32_t pathSize, float* steerPos, uint8_t& steerPosFlag,
			       	           dtPolyRef& steerPosRef, float* outPoints = 0, int32_t* outPointCount = 0 );



  };

}
