#pragma once

#include "Action.h"
#include <Exd/Structs.h>

namespace Sapphire::World::Action
{
  class MountAction : public Action
  {
  public:
    MountAction( Entity::CharaPtr source, uint16_t mountId, uint32_t sequence,
                 std::shared_ptr< Excel::ExcelStruct< Excel::Action > > actionData );
    virtual ~MountAction() = default;

    bool preCheck( RequestFailure* failure = nullptr ) override;

    void start() override;

    void execute() override;

    uint32_t getActionKey() const override
    {
      return m_mountId;
    }

  private:
    uint16_t m_mountId;
  };
}