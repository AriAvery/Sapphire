#include "SlithyAction.h"

class ActionToad : public Sapphire::ScriptAPI::SlithyAction
{
public:
  ActionToad() : SlithyAction( 3219 ) {}
};

EXPOSE_SCRIPT( ActionToad );
