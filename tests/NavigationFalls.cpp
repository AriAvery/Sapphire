#include "nav/TiledNavmeshGenerator.h"
#include <Navi/NaviProvider.h>
#include "xiv_offline/CompanionNavigation.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
using Sapphire::Common::Navi::NaviProvider;
using Sapphire::Common::Vector3;

static void check( bool ok, const char* message )
{
  if( !ok )
    throw std::runtime_error( message );
}

// A sheer drop at x=0, optionally fenced off. There is no uphill route.
static void build( const std::string& name, bool fence )
{
  const auto dir = fs::path( "navi" ) / name;
  fs::create_directories( dir );
  auto path = dir / ( name + ".obj" );
  std::ofstream out( path );
  out << "v -12 6 -10\nv -12 6 10\nv 0 6 10\nv 0 6 -10\n"
         "v 0 0 -10\nv 0 0 10\nv 12 0 10\nv 12 0 -10\n"
         "f 1 2 3\nf 1 3 4\nf 5 6 7\nf 5 7 8\nf 4 3 6\nf 4 6 5\n";
  if( fence )
    out << "v 0 8 -10\nv 0 8 10\nf 4 9 10\nf 4 10 3\n";
  out.close();
  TiledNavmeshGenerator generator;
  check( generator.init( path.string() ) && generator.buildTiledCache(), "build" );
  generator.saveNavmesh( name );
}

static int inspect( const dtNavMesh& mesh )
{
  int count = 0, detached = 0;
  for( int i = 0; i < mesh.getMaxTiles(); ++i )
  {
    auto tile = mesh.getTile( i );
    if( !tile || !tile->header )
      continue;
    for( int j = 0; j < tile->header->offMeshConCount; ++j )
    {
      const auto& c = tile->offMeshCons[ j ];
      check( c.pos[ 1 ] > c.pos[ 4 ] && !c.flags, "non-descending or bidirectional link" );
      const auto& poly = tile->polys[ c.poly ];
      unsigned ends = 0;
      for( auto k = poly.firstLink; k != DT_NULL_LINK; k = tile->links[ k ].next )
        if( tile->links[ k ].edge < 2 )
          ends |= 1u << tile->links[ k ].edge;
      if( ends != 3 )
        ++detached;
      ++count;
    }
  }
  std::cout << count << " drops, " << detached << " detached\n";
  check( !detached, "unattached fall" );
  return count;
}

// Exercise a real route without relying on fixed client coordinates. Prefer
// a drop of at least three units so arrival cannot be a normal step down.
static void exerciseMap( NaviProvider& nav )
{
  const auto& mesh = *nav.getNavMesh();
  int trials = 0;
  for( int i = 0; i < mesh.getMaxTiles() && trials < 20; ++i )
  {
    auto tile = mesh.getTile( i );
    if( !tile || !tile->header )
      continue;
    for( int j = 0; j < tile->header->offMeshConCount && trials < 20; ++j )
    {
      const auto* p = tile->offMeshCons[ j ].pos;
      if( p[ 1 ] - p[ 4 ] < 3.f )
        continue;
      ++trials;
      const Vector3 start{ p[ 0 ], p[ 1 ], p[ 2 ] }, end{ p[ 3 ], p[ 4 ], p[ 5 ] };
      const auto id = nav.addAgent( start, 0.5f, 5.f );
      check( id >= 0, "spawn on map" );
      nav.setMoveTarget( id, end );
      for( int step = 0; step < 60; ++step )
      {
        nav.update( 0.05f );
        if( nav.justLanded( id ) && std::abs( nav.getAgentPos( id ).y - end.y ) < 0.5f )
        {
          std::cout << "Traversed drop from " << start.x << ", " << start.y << ", " << start.z
                    << " to " << end.x << ", " << end.y << ", " << end.z << '\n';
          return;
        }
      }
      nav.removeAgent( id );
    }
  }
  check( trials == 0, "no sampled map traversal reached the landing" );
}

static void exercise( NaviProvider& nav )
{
  const Vector3 top{ -5, 6, 0 }, bottom{ 5, 0, 0 };
  const auto reachable = [&] {
    check( nav.isPointReachable( top, bottom ), "downhill path" );
    check( !nav.isPointReachable( bottom, top ), "uphill path" );
  };
  reachable();
  auto count = inspect( *nav.getNavMesh() );
  check( count > 1, "ledge coverage" );
  dtObstacleRef door = 0;
  for( bool enable : { true, false } )
  {
    check( nav.toggleObstacle( door, { -3, 5, 1 }, 0.6f, 3.f, enable ), "obstacle" );
    nav.update( 0.05f );
    check( inspect( *nav.getNavMesh() ) == count, "links changed on rebuild" );
    reachable();
  }
  check( nav.findFollowPath( top, bottom ).empty(), "instant displacement used a drop" );
  const Vector3 center{ 0, 4, 0 }, half{ 0.45f, 4, 12 };
  check( nav.toggleBox( door, center, half, 0, true ), "close gate" );
  nav.update( 0.05f );
  check( !nav.isPointReachable( top, bottom ), "closed gate" );
  check( nav.toggleBox( door, center, half, 0, false ), "open gate" );
  nav.update( 0.05f );
  reachable();
  auto id = nav.addAgent( top, 0.5f, 5.f );
  check( id >= 0, "spawn" );
  nav.setMoveTarget( id, bottom );
  int descending = 0;
  bool landed = false;
  float previous = top.y, step = 0;
  for( int i = 0; i < 160; ++i )
  {
    nav.update( 0.05f );
    auto p = nav.getAgentPos( id );
    if( nav.isFalling( id ) )
    {
      check( !landed, "second fall" );
      if( p.y < 5.9f )
      {
        check( previous - p.y > step && p.y > 0.f, "gravity" );
        step = previous - p.y;
        ++descending;
        nav.setMoveTarget( id, top );
      }
      previous = p.y;
    }
    if( nav.justLanded( id ) )
    {
      check( p.y < 0.5f && p.x > 0.f, "landing" );
      landed = true;
    }
  }
  check( descending >= 6 && landed && nav.getAgentPos( id ).x > 4.f, "pursuit after landing" );
}

static void companion()
{
  auto provider = std::make_shared< NaviProvider >( "step" );
  check( provider->init( "navi" ), "companion mesh" );
  Sapphire::World::CompanionNavigation crowd( provider );
  const Vector3 top{ -5, 6, 0 }, bottom{ 5, 0, 0 };
  Vector3 pos{}, destination{};
  check( crowd.place( 0, top, top, pos ) && crowd.walkTo( 0, bottom, 5.f, destination ), "companion path" );
  bool stopped = false;
  float prev = top.y;
  for( uint64_t t = 50; t <= 5000; t += 50 )
  {
    crowd.update( t, {} );
    check( crowd.sample( 0, pos ), "companion position" );
    if( crowd.isFalling( 0 ) && pos.y < 5.f )
    {
      check( pos.y < prev, "ground correction interrupted gravity" );
      if( !stopped )
      {
        crowd.stop( 0 );
        stopped = true;
      }
    }
    prev = pos.y;
  }
  check( stopped && pos.y < 0.5f && pos.x > 0 && pos.x < 2.f, "companion stop on landing" );
  check( !crowd.walkTo( 0, top, 5.f, destination ), "companion climbed back up" );

  // A new visitor must never inherit an active animation from the previous occupant.
  check( crowd.place( 0, top, top, pos ) && crowd.walkTo( 0, bottom, 5.f, destination ), "second path" );
  bool replaced = false;
  for( uint64_t t = 5050; t <= 9000; t += 50 )
  {
    crowd.update( t, {} );
    if( !replaced && crowd.isFalling( 0 ) )
    {
      crowd.remove( 0 );
      check( crowd.place( 0, top, top, pos ), "replace visitor" );
      replaced = true;
    }
  }
  check( replaced && crowd.sample( 0, pos ) && pos.y > 5.9f, "reused agent continued falling" );
}

int main( int argc, char** argv )
try
{
  if( argc == 3 )
  {
    NaviProvider nav( argv[ 2 ] );
    check( nav.init( argv[ 1 ] ), "load staged map" );
    inspect( *nav.getNavMesh() );
    exerciseMap( nav );
    return 0;
  }
  const auto scratch = fs::current_path() / "navigation-fall-fixture";
  fs::create_directories( scratch );
  fs::current_path( scratch );
  build( "step", false );
  build( "fenced", true );
  NaviProvider fenced( "fenced" );
  check( fenced.init( "navi" ) && !inspect( *fenced.getNavMesh() ), "fenced drop" );
  auto cache = fs::path( "navi/step/step.navmesh_cache" );
  for( int i = 0; i < 5; ++i )
  {
    if( i == 1 )
      check( fs::remove( cache ), "remove fixture cache" );
    if( i == 3 )
    {
      // A newer but unrelated cache is not proof of correct connectivity.
      fs::copy_file( "navi/fenced/fenced.navmesh_cache", cache, fs::copy_options::overwrite_existing );
      fs::last_write_time( cache, fs::file_time_type::clock::now() );
    }
    if( i == 4 )
      fs::last_write_time( cache, fs::last_write_time( "navi/step/step.nav" ) - std::chrono::hours( 1 ) );
    NaviProvider nav( "step" );
    check( nav.init( "navi" ) && fs::exists( cache ), "load or regenerate" );
    exercise( nav );
  }
  fs::copy_file( cache, "navi/fenced/fenced.navmesh_cache", fs::copy_options::overwrite_existing );
  NaviProvider repaired( "fenced" );
  check( repaired.init( "navi" ) && !inspect( *repaired.getNavMesh() ), "stale drop crossed fence" );
  companion();
  std::cout << "Navigation fall tests passed\n";
  return 0;
}
catch( const std::exception& e )
{
  std::cerr << "Navigation fall test failed: " << e.what() << '\n';
  return 1;
}
