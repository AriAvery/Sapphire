#include "DbWorker.h"
#include "Operation.h"
#include "Util/LockedWaitQueue.h"

using namespace Sapphire::Common;

Sapphire::Db::DbWorker::DbWorker( Util::LockedWaitQueue< std::shared_ptr< Operation > >* newQueue,
                                  DbConnection* pConn )
{
  m_pConn = pConn;
  m_queue = newQueue;
  m_cancelationToken = false;
  m_workerThread = std::thread( &DbWorker::workerThread, this );
}

Sapphire::Db::DbWorker::~DbWorker()
{
  m_cancelationToken = true;
  m_queue->cancel();
  m_workerThread.join();
}

void Sapphire::Db::DbWorker::workerThread()
{
  if( !m_queue )
    return;

  while( true )
  {
    std::shared_ptr< Operation > operation = nullptr;

    if( !m_queue->waitAndPop( operation ) )
      return;

    if( operation )
    {
      operation->setConnection( m_pConn );
      operation->call();
      operation.reset();
    }
    m_queue->taskDone();
    if( m_cancelationToken )
      return;
  }
}
