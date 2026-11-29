#pragma once

#include <CKInputManager.h>

class IInputAccess {
public:
    virtual ~IInputAccess() = default;

    virtual CKInputManager *GetInputManager() const = 0;
};
