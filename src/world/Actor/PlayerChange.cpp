#include "Player.h"
#include "PlayerChange.h"
#include <Inventory/Item.h>
#include <Inventory/ItemContainer.h>

using namespace Sapphire;
using namespace Sapphire::Entity;

bool Player::commitChange( const std::function< bool( Db::Transaction& ) >& work )
{
  if( m_change )
    return work( *m_change->tx );

  struct Rejected {};
  PlayerChange change( m_change );
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  try
  {
    db.transaction( [&]( Db::Transaction& tx )
    {
      change.tx = &tx;
      m_change = &change;
      if( !work( tx ) )
        throw Rejected{};
      for( auto bag : change.bags )
        flushInventory( bag );
    } );
  }
  catch( const Rejected& )
  {
    return false;
  }

  m_change = nullptr;
  change.undo.clear();
  for( auto& publish : change.publish )
    publish();
  return true;
}

void Player::afterCommit( std::function< void() > publish )
{
  if( m_change )
    m_change->publish.push_back( std::move( publish ) );
  else
    publish();
}

void Player::changeStack( const ItemPtr& item, uint32_t quantity )
{
  if( m_change )
    m_change->undo.emplace_back( [item, before = item->getStackSize()] { item->setStackSize( before ); } );
  item->setStackSize( quantity );
}

void Player::changeSlot( const ItemContainerPtr& container, uint16_t slot, const ItemPtr& item )
{
  if( m_change )
    m_change->undo.emplace_back( [container, slot, before = container->getItem( slot )] { container->setItem( slot, before ); } );
  container->setItem( slot, item );
}
