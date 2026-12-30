#pragma once

#include <Common.h>
#include <Database/DatabaseDef.h>
#include <Service.h>
#include <functional>
#include <set>
#include <vector>

namespace Sapphire::Entity
{
  // Lives on the owning world thread, for exactly one synchronous transaction.
  // Nested grants, bag edits and rewards share its connection and commit point.
  struct PlayerChange
  {
    explicit PlayerChange( PlayerChange*& active ) : current( active ) {}
    ~PlayerChange()
    {
      current = nullptr;
      for( auto it = undo.rbegin(); it != undo.rend(); ++it )
        ( *it )();
    }

    template< typename T >
    void remember( T& value )
    {
      undo.emplace_back( [&value, original = value]() mutable { value = std::move( original ); } );
    }

    PlayerChange*& current;
    Db::Transaction* tx = nullptr;
    std::set< Common::InventoryType > bags;
    std::vector< std::function< void() > > undo;
    std::vector< std::function< void() > > publish;
  };

  // Individual writes (e.g. a friend-list edit) also work outside a full save.
  template< typename... Args >
  uint64_t writePlayer( PlayerChange* change, const Args&... args )
  {
    if( change )
      return change->tx->execute( args... );
    return Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref().execute( args... );
  }
}
