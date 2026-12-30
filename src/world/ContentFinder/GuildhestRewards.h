#pragma once

#include <Actor/Player.h>
#include <Database/DatabaseDef.h>
#include <Exd/ExdData.h>
#include <Logging/Logger.h>
#include <Service.h>

namespace Sapphire::World
{
  // The world serializes duty completions for a character. Keep the bonus mask
  // separate from the character-wide unlocks and from asynchronous EXP saves.
  inline bool claimGuildhestBonus( Entity::Player& player, uint32_t contentId )
  {
    if( contentId < 10001 || contentId > 10014 )
      return false;
    auto& exd = Common::Service< Data::ExdData >::ref();
    const auto job = exd.getRow< Excel::ClassJob >( static_cast< uint8_t >( player.getClass() ) );
    if( !job || job->data().WorkIndex < 0 )
      return false;

    const auto bit = 1u << ( contentId - 10001 );
    const auto where = fmt::format( " WHERE CharacterId = {} AND ClassIdx = {}",
                                    player.getCharacterId(), static_cast< int >( job->data().WorkIndex ) );
    auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
    auto row = db.queryOne( "SELECT GuildhestBonuses FROM characlass" + where );
    if( !row )
    {
      Logger::warn( "No class record for guildhest {} bonus", contentId );
      return false;
    }
    if( row->get< uint32_t >( Mysql::Column( "GuildhestBonuses" ) ) & bit )
      return false;
    row.reset();
    db.execute( "UPDATE characlass SET GuildhestBonuses = GuildhestBonuses | " + std::to_string( bit ) + where );
    row = db.queryOne( "SELECT GuildhestBonuses FROM characlass" + where );
    const auto bonuses = row ? row->get< uint16_t >( Mysql::Column( "GuildhestBonuses" ) ) : 0;
    if( !( bonuses & bit ) )
    {
      return false;
    }
    player.getDutyProgress().setGuildhestBonuses( job->data().WorkIndex, bonuses );
    return true;
  }
}
