#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <queue>
#include <utility>

namespace Sapphire::Common::Util
{
  // Empty T marks an exhausted queue. Closing wakes every waiter after queued work drains.
  template< typename T >
  class LockedWaitQueue
  {
  public:
    void push( T value )
    {
      {
        std::lock_guard< std::mutex > lock( m_mutex );
        if( m_closed )
          return;
        m_queue.push( std::move( value ) );
      }
      m_ready.notify_one();
    }

    // Opt-in tracking keeps popped values counted until completePop().
    T waitAndPop( bool trackInFlight = false )
    {
      std::unique_lock< std::mutex > lock( m_mutex );
      m_ready.wait( lock, [&] { return m_closed || !m_queue.empty(); } );
      if( m_queue.empty() )
        return {};
      if( trackInFlight )
        m_inFlight.fetch_add( 1, std::memory_order_relaxed );
      return pop();
    }

    T tryPop()
    {
      std::lock_guard< std::mutex > lock( m_mutex );
      return pop();
    }

    void completePop()
    {
      {
        std::lock_guard< std::mutex > lock( m_mutex );
        m_inFlight.fetch_sub( 1, std::memory_order_relaxed );
      }
      m_idle.notify_all();
    }

    void waitUntilIdle()
    {
      std::unique_lock< std::mutex > lock( m_mutex );
      m_idle.wait( lock, [&]
      {
        return m_queue.empty() && m_inFlight.load( std::memory_order_relaxed ) == 0;
      } );
    }

    void close()
    {
      {
        std::lock_guard< std::mutex > lock( m_mutex );
        m_closed = true;
      }
      m_ready.notify_all();
    }

  private:
    T pop()
    {
      if( m_queue.empty() )
        return {};
      auto value = std::move( m_queue.front() );
      m_queue.pop();
      return value;
    }

    std::mutex m_mutex;
    std::condition_variable m_ready;
    std::condition_variable m_idle;
    std::queue< T > m_queue;
    bool m_closed = false;
    std::atomic< std::size_t > m_inFlight{ 0 };
  };
}
