#include "SapphireApi.h"
#include <Crypt/base64.h>
#include <Crypt/Random.h>
#include "Session.h"
#include "PlayerMinimal.h"
#include <time.h>

#include "xiv_offline/OfflineCharacterId.h"
#include "xiv_offline/OfflineMode.h"
#include <algorithm>
#include <sstream>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include <Database/DatabaseDef.h>

using namespace Sapphire::Api;

namespace
{
  uint64_t nextCharacterId( uint64_t last )
  {
    if( last == UINT64_MAX )
      throw std::overflow_error( "Character ID space exhausted" );
    // The local client's profile range must never be used by normal worlds.
    return last + 1 == FirstOfflineId ? LastOfflineId + 1 : last + 1;
  }
}

bool SapphireApi::login( const std::string& username, const std::string& pass, std::string& sId )
{
  // check if a user with that name / password exists
  auto account = g_charaDb.queryOne( Db::ZoneDbStatements::ACCOUNT_SEL_BY_NAME_PASS, username, pass );
  // found?
  if( !account )
    return false;

  // user found, proceed
  uint32_t accountId = account->get< uint32_t >( 1 );

  // Preserve the lobby's 62 hexadecimal characters without reseeding the global RNG.
  do
  {
    sId = Common::Util::randomHexToken( 31 );
  }
  while( m_sessionMap.find( sId ) != m_sessionMap.end() );

  return insertSession( accountId, sId );
}


bool SapphireApi::insertSession( const uint32_t accountId, std::string& sId )
{
  // create session for the new sessionid and store to sessionlist
  auto pSession = std::make_shared< Session >();
  pSession->setAccountId( accountId );
  pSession->setSessionId( sId.c_str() );

  m_sessionMap[ sId ] = pSession;

  return true;
}

bool SapphireApi::createAccount( const std::string& username, const std::string& pass, std::string& sId )
{
  try
  {
    g_charaDb.execute( Db::ACCOUNT_INS, username, pass, static_cast< uint32_t >( time( nullptr ) ) );
  }
  catch( const Mysql::Error& error )
  {
    if( error.code() == 1062 )
      return false;
    throw;
  }
  return login( username, pass, sId );
}

SapphireApi::CharacterIds SapphireApi::createCharacter( const uint32_t accountId, const std::string& name,
                                                        const std::string& infoJson, const uint32_t gmRank )
{
  if( name.empty() || name.size() > 32 || name.find( '\0' ) != std::string::npos )
    throw std::invalid_argument( "Invalid character name" );
  Api::PlayerMinimal newPlayer;

  newPlayer.setAccountId( accountId );
  newPlayer.setName( name.c_str() );

  auto json = nlohmann::json::parse( infoJson );

  const char* ptr = infoJson.c_str() + 50;

  std::string lookPart( ptr );
  auto pos = lookPart.find_first_of( "]" );
  if( pos != std::string::npos )
  {
    lookPart = lookPart.substr( 0, pos + 1 );
  }

  std::vector< int32_t > tmpVector;
  std::vector< int32_t > tmpVector2;

  for( auto& v : json[ "content" ] )
  {
    if( v.is_array() )
    {
      for( auto& vs : v )
      {
        tmpVector.push_back( std::stoi( std::string( vs ) ) );
      }
    }

    if( !v.empty() && !v.is_array() )
      tmpVector2.push_back( std::stoi( std::string( v ) ) );
  }

  // leaving this in for now for reference
  // BOOST_FOREACH( boost::property_tree::ptree::value_type& v, pt.get_child( "content" ) )
  //       {
  //         boost::property_tree::ptree subtree1 = v.second;
  //         BOOST_FOREACH( boost::property_tree::ptree::value_type& vs, subtree1 )
  //               {
  //                 boost::property_tree::ptree subtree2 = vs.second;
  //                 //std::cout << vs.second.data();
  //                 tmpVector.push_back( std::stoi( vs.second.data() ) );
  //               }
  //         if( !v.second.data().empty() )
  //           tmpVector2.push_back( std::stoi( v.second.data() ) );
  //       }

  std::vector< int32_t >::iterator it = tmpVector.begin();
  for( int32_t i = 0; it != tmpVector.end(); ++it, i++ )
  {
    newPlayer.setLook( i, *it );
  }

  std::string rest = infoJson.substr( pos + 53 );

  newPlayer.setVoice( tmpVector2.at( 0 ) );
  newPlayer.setGuardianDeity( tmpVector2.at( 1 ) );
  newPlayer.setBirthDay( tmpVector2.at( 3 ), tmpVector2.at( 2 ) );
  newPlayer.setClass( tmpVector2.at( 4 ) );
  newPlayer.setTribe( tmpVector2.at( 5 ) );
  newPlayer.setGmRank( Sapphire::Common::isOfflineSession() ? 0 : gmRank );

  g_charaDb.transaction( [&]( Db::Transaction& tx )
  {
    auto ids = tx.queryOne( "SELECT LastEntity, LastCharacter, LastOffline FROM charactersequence WHERE Id = 1 FOR UPDATE" );
    if( !ids || ids->get< uint32_t >( 1 ) == UINT32_MAX )
      throw std::runtime_error( "Unable to allocate character IDs" );

    const bool offline = Common::isOfflineSession();
    newPlayer.setId( ids->get< uint32_t >( 1 ) + 1 );
    newPlayer.setCharacterId( offline ? getOfflineCharacterId( ids->get< uint64_t >( 3 ) )
                                      : nextCharacterId( ids->get< uint64_t >( 2 ) ) );
    tx.execute( "UPDATE charactersequence SET LastEntity = " + std::to_string( newPlayer.getId() ) +
                ( offline ? ", LastOffline = " : ", LastCharacter = " ) +
                std::to_string( newPlayer.getCharacterId() ) + " WHERE Id = 1" );
    newPlayer.saveAsNew( tx );
  } );

  return { newPlayer.getId(), newPlayer.getCharacterId() };
}

bool SapphireApi::deleteCharacter( const std::string& name, uint32_t accountId )
{
  bool deleted = false;
  g_charaDb.transaction( [&]( Db::Transaction& tx )
  {
    auto matches = tx.query( Db::CHARA_LOCK_FOR_DELETE, accountId, name );
    if( matches.size() != 1 )
      return;

    const auto id = ( *matches.begin() ).get< uint64_t >( 1 );
    if( !id )
      return;

    // Do not orphan an estate, company, stored furnishing or linkshell. Their
    // owners must transfer them or leave before deleting this character.
    auto allowed = tx.queryOne( Db::CHARA_CAN_DELETE, id, id, id, id, id, id, id );
    if( !allowed || !allowed->get< bool >( 1 ) )
      return;

    const auto where = " WHERE CharacterId = " + std::to_string( id );
    for( const char* table : { "characlass", "charaglobalitem", "charainfoblacklist", "charainfofriendlist",
                               "charainfolinkshell", "charainfosearch", "charaitemcrystal", "charaiteminventory",
                               "charaitemgearset", "charaquest", "charainfoachievement", "charaitemcurrency",
                               "charamonsternote", "charastatus", "charatribaljournal", "charainfo" } )
      tx.execute( "DELETE FROM " + std::string( table ) + where );
    deleted = true;
  } );
  return deleted;
}

std::vector< PlayerMinimal > SapphireApi::getCharList( uint32_t accountId )
{

  std::vector< Api::PlayerMinimal > charList;

  for( auto row : g_charaDb.query( Db::ZoneDbStatements::CHARA_SEL_BY_ACCOUNT_ID, accountId ) )
  {
    Api::PlayerMinimal player;

    player.load( row.get< uint64_t >( 1 ) );

    charList.push_back( player );
  }
  return charList;
}

bool SapphireApi::checkNameTaken( std::string_view name )
{
  return g_charaDb.queryOne( Db::ZoneDbStatements::CHARA_SEL_BY_NAME, std::string( name ) ).has_value();
}

uint32_t SapphireApi::getNextEntityId()
{
  auto ids = g_charaDb.queryOne( "SELECT LastEntity FROM charactersequence WHERE Id = 1" );
  if( !ids || ids->get< uint32_t >( 1 ) == UINT32_MAX )
    throw std::runtime_error( "Unable to preview entity ID" );
  return ids->get< uint32_t >( 1 ) + 1;
}

uint64_t SapphireApi::getNextCharaId()
{
  auto ids = g_charaDb.queryOne( "SELECT LastCharacter, LastOffline FROM charactersequence WHERE Id = 1" );
  if( !ids )
    throw std::runtime_error( "Missing character sequence" );
  return Common::isOfflineSession() ? getOfflineCharacterId( ids->get< uint64_t >( 2 ) )
                                     : nextCharacterId( ids->get< uint64_t >( 1 ) );
}

int SapphireApi::checkSession( const std::string& sId )
{
  auto it = m_sessionMap.find( sId );

  if( it == m_sessionMap.end() )
    return -1;

  return it->second->getAccountId();
}


bool SapphireApi::removeSession( const std::string& sId )
{
  auto it = m_sessionMap.find( sId );

  if( it != m_sessionMap.end() )
    m_sessionMap.erase( sId );

  return true;
}
