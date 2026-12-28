#pragma once

#include "DMeshLoader.h"
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <string>
#include <vector>

class DMeshAnimator
{
public:
    void SetModel(const DMeshModel* model);
    const DMeshModel* GetModel() const { return m_Model; }

    bool HasClip(const std::string& clipName) const;
    bool Play(const std::string& clipName, bool loop = true,
              float crossfadeDuration = 0.08f, float speed = 1.0f);
    void Stop();
    void Update(float dt);

    bool IsPlaying() const { return m_Playing; }
    const std::string& GetCurrentClipName() const { return m_CurrentClipName; }
    float GetCurrentTime() const { return m_Time; }

    const std::vector<glm::mat4>& GetNodeTransforms() const { return m_WorldTransforms; }
    glm::mat4 GetNodeWorldTransform(const std::string& nodeName) const;

private:
    struct NodePose
    {
        glm::vec3 position{ 0.0f };
        glm::quat rotation{ 1.0f, 0.0f, 0.0f, 0.0f };
        glm::vec3 scale{ 1.0f };
    };

    void ResetToRestPose();
    void SampleClipPose(int clipIndex, float time, std::vector<NodePose>& outPose) const;
    void RebuildWorldTransforms(const std::vector<NodePose>& pose);

    const DMeshModel* m_Model = nullptr;
    int m_CurrentClipIndex = -1;
    std::string m_CurrentClipName;
    float m_Time = 0.0f;
    float m_Speed = 1.0f;
    bool m_Looping = true;
    bool m_Playing = false;

    float m_CrossfadeDuration = 0.0f;
    float m_CrossfadeElapsed = 0.0f;
    std::vector<NodePose> m_BlendStartPose;
    std::vector<NodePose> m_CurrentPose;
    std::vector<glm::mat4> m_WorldTransforms;
};
