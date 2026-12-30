#pragma once

#include "DbCommon.h"
#include <MySqlConnection.h>

namespace Sapphire::Db
{
  // Named locks belong to a MySQL session. Never borrow a pool connection for
  // the lifetime of a login: even SyncThreads=1 must still be able to save.
  class CharacterLease
  {
  public:
    explicit CharacterLease( const ConnectionInfo& info ) :
      m_connection( info.host, info.user, info.password, { { Mysql::Option::OptReconnect, "0" } }, info.port )
    {
      m_connection.setSchema( info.database );
    }

    uint64_t claim( uint32_t entityId )
    {
      // Serialize acquisition with CHARA_LOCK_FOR_DELETE. Disconnect releases
      // the named lock, including after an unclean world shutdown.
      m_connection.beginTransaction();
      auto row = m_connection.queryOne( "SELECT CharacterId FROM charainfo WHERE EntityId = " +
                                        std::to_string( entityId ) + " FOR UPDATE" );
      if( !row )
        return 0;
      const auto id = row->get< uint64_t >( 1 );
      auto acquired = m_connection.queryOne( "SELECT GET_LOCK(CONCAT(LEFT(DATABASE(),32), ':avatar:', " +
                                             std::to_string( id ) + "), 0)" );
      m_connection.commitTransaction();
      return acquired && acquired->get< bool >( 1 ) ? id : 0;
    }

    bool alive() { return m_connection.ping(); }

  private:
    Mysql::Connection m_connection;
  };
}
