// Opt-in: uses connection-local temporary tables and terminates only this test's
// own leased session. No persistent tables, accounts or global settings are changed.
#include "TestDatabase.h"
#include <iostream>

using namespace Sapphire::Db;
using Pool = DbWorkerPool< ZoneDbConnection >;

struct ReturnsBool
{
  bool operator()( Transaction& ) const { return false; }
};
static_assert( !std::is_constructible_v< TransactionWork, ReturnsBool > );

static constexpr auto createTable = "CREATE TEMPORARY TABLE sapphire_tx_test (id INT PRIMARY KEY) ENGINE=InnoDB";
static constexpr auto countRows = "SELECT COUNT(*) FROM sapphire_tx_test";

static void checkTransactions( Pool& db )
{
  db.execute( createTable );
  db.transaction( []( Transaction& tx )
  {
    CHECK( tx.execute( "INSERT INTO sapphire_tx_test VALUES (1), (2)" ) == 2 );
    CHECK( tx.execute( "UPDATE sapphire_tx_test SET id = 4 WHERE id = 3" ) == 0 );
    CHECK( tx.queryOne( countRows )->get< int >( 1 ) == 2 );
  } );
  CHECK( db.queryOne( countRows )->get< int >( 1 ) == 2 );

  bool rejected = false;
  try
  {
    db.transaction( []( Transaction& tx )
    {
      tx.execute( "DELETE FROM sapphire_tx_test WHERE id = 1" );
      try { tx.execute( "INSERT INTO sapphire_tx_test VALUES (2)" ); }
      catch( const Mysql::Error& error ) { CHECK( error.code() == 1062 && error.sqlState() == "23000" ); }
    } );
  }
  catch( const Mysql::Error& ) { rejected = true; }
  CHECK( rejected && db.queryOne( countRows )->get< int >( 1 ) == 2 );

  try
  {
    db.transaction( []( Transaction& tx )
    {
      tx.execute( "DELETE FROM sapphire_tx_test" );
      throw std::logic_error( "caller abort" );
    } );
  }
  catch( const std::logic_error& error ) { CHECK( std::string_view( error.what() ) == "caller abort" ); }
  CHECK( db.execute( "DELETE FROM sapphire_tx_test" ) == 2 );
}

static void checkItemIds( Pool& db )
{
  // Exercise the real key definition without touching player inventory.
  db.execute( "CREATE TEMPORARY TABLE sapphire_items LIKE charaglobalitem" );
  db.transaction( []( Transaction& tx )
  {
    tx.execute( "INSERT INTO sapphire_items (CharacterId, catalogId, stack) VALUES (10, 4552, 1)" );
    const auto first = tx.lastInsertId();
    tx.execute( "INSERT INTO sapphire_items (CharacterId, catalogId, stack) VALUES (11, 4552, 1)" );
    const auto second = tx.lastInsertId();
    CHECK( first != 0 && second > first );
    CHECK( tx.execute( "UPDATE sapphire_items SET stack = 2 WHERE itemId = " + std::to_string( first ) ) == 1 );
    CHECK( tx.queryOne( "SELECT stack FROM sapphire_items WHERE CharacterId = 11" )->get< int >( 1 ) == 1 );
  } );
  bool rejected = false;
  try
  {
    db.execute( "UPDATE sapphire_items SET itemId = 1" );
  }
  catch( const Mysql::Error& e ) { rejected = e.code() == 1062; }
  CHECK( rejected );
}

static void checkRecovery( Pool& db, const ConnectionInfo& info )
{
  Mysql::Connection observer( info.host, info.user, info.password, {}, info.port );
  for( const bool failAtCommit : { false, true } )
  {
    const auto oldId = db.queryOne( "SELECT CONNECTION_ID()" )->get< uint64_t >( 1 );
    int attempts = 0;
    bool failed = false;
    try
    {
      db.transaction( [&]( Transaction& tx )
      {
        ++attempts;
        CHECK( tx.queryOne( "SELECT CONNECTION_ID()" )->get< uint64_t >( 1 ) == oldId );
        observer.execute( "KILL CONNECTION " + std::to_string( oldId ) );
        if( !failAtCommit )
          tx.queryOne( ACCOUNT_SEL_MAX_ID );
      } );
    }
    catch( const Mysql::Error& error )
    {
      failed = true;
      if( failAtCommit )
        CHECK( std::string_view( error.what() ).find( "outcome unknown" ) != std::string_view::npos );
    }
    CHECK( failed && attempts == 1 );
    CHECK( db.queryOne( ACCOUNT_SEL_MAX_ID ) );
    CHECK( db.queryOne( "SELECT CONNECTION_ID()" )->get< uint64_t >( 1 ) != oldId );
  }
}

// Even an empty queue can have a write in progress. Waiting must include it,
// and the same pool must still accept work afterwards.
static void checkWriteBarrier( Pool& db )
{
  using namespace std::chrono_literals;
  std::promise< void > started, release;
  auto write = db.asyncTransaction( [&, ready = release.get_future().share()]( Transaction& tx )
  {
    started.set_value();
    ready.wait();
    CHECK( tx.queryOne( "SELECT 1" ) );
  } );
  started.get_future().wait();
  auto idle = std::async( std::launch::async, [&] { db.waitForWrites(); } );
  const auto blocked = idle.wait_for( 100ms );
  release.set_value();
  idle.get();
  CHECK( blocked == std::future_status::timeout );
  CHECK( write.wait_for( 0ms ) == std::future_status::ready );
  write.get();
}

static void checkQueue( Pool& db )
{
  db.asyncExecute( createTable );
  auto aborted = db.asyncTransaction( []( Transaction& tx )
  {
    tx.execute( "INSERT INTO sapphire_tx_test VALUES (1)" );
    tx.execute( "INSERT INTO sapphire_tx_test VALUES (1)" );
  } );
  bool failed = false;
  try { aborted.get(); }
  catch( const Mysql::Error& error ) { failed = error.code() == 1062; }
  CHECK( failed );

  // A raw queued failure must not stop the worker. Block it until all later jobs are queued.
  std::promise< void > release;
  auto barrier = db.asyncTransaction( [ready = release.get_future().share()]( Transaction& tx )
  {
    CHECK( tx.queryOne( countRows )->get< int >( 1 ) == 0 );
    ready.wait();
  } );
  db.asyncExecute( "SELECT FROM" );
  for( int i = 0; i < 32; ++i )
    db.asyncExecute( "INSERT INTO sapphire_tx_test VALUES (" + std::to_string( i ) + ")" );
  auto drained = db.asyncTransaction( []( Transaction& tx )
  {
    CHECK( tx.queryOne( countRows )->get< int >( 1 ) == 32 );
  } );
  release.set_value();
  db.close();
  barrier.get();
  drained.get();
}

int main( int argc, char** argv ) try
{
  auto info = testDatabase( argc, argv );
  Pool db;
  CHECK( db.open( info ) );
  checkTransactions( db );
  checkItemIds( db );
  checkRecovery( db, info );
  checkWriteBarrier( db );
  checkQueue( db );
  CHECK( db.open( info ) && db.queryOne( ACCOUNT_SEL_MAX_ID ) );
  std::cout << "Database transaction, recovery and queue checks passed\n";
  return 0;
}
catch( const std::exception& error )
{
  std::cerr << error.what() << '\n';
  return 1;
}
