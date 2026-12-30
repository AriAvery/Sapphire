#include "SlithyAction.h"

class ActionStandardRetrieval : public Sapphire::ScriptAPI::SlithyAction
{
public:
  ActionStandardRetrieval() : SlithyAction( 3221 ) {}
};

EXPOSE_SCRIPT( ActionStandardRetrieval );
