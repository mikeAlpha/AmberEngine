#include "MineLevel.h"

#include <iostream>
#include <memory>

namespace
{
    const bool registered = [] {
        RegisterMineSceneComponents();
        std::string error;
        if (!AbstractScene::RegisterType("depths", [] {
                return std::make_unique<MineLevel>();
            }, &error))
        {
            std::cerr << "[SceneModule] " << error << "\n";
            return false;
        }
        return true;
    }();
}
