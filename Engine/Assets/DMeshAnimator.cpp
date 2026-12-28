#include "DMeshAnimator.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace
{
    glm::vec3 SampleVec3Keys(const std::vector<DMesh::AnimVec3Key>& keys, float time,
                             const glm::vec3& fallback)
    {
        if (keys.empty())
            return fallback;
        if (keys.size() == 1 || time <= keys.front().time)
            return keys.front().value;
        if (time >= keys.back().time)
            return keys.back().value;

        auto it = std::upper_bound(keys.begin(), keys.end(), time,
            [](float t, const DMesh::AnimVec3Key& key) { return t < key.time; });
        const size_t idx1 = static_cast<size_t>(std::distance(keys.begin(), it));
        const size_t idx0 = idx1 - 1;
        const float dt = keys[idx1].time - keys[idx0].time;
        const float alpha = dt > 1e-6f ? std::clamp((time - keys[idx0].time) / dt, 0.0f, 1.0f) : 0.0f;
        return glm::mix(keys[idx0].value, keys[idx1].value, alpha);
    }

    glm::quat SampleQuatKeys(const std::vector<DMesh::AnimQuatKey>& keys, float time,
                             const glm::quat& fallback)
    {
        if (keys.empty())
            return glm::normalize(fallback);
        if (keys.size() == 1 || time <= keys.front().time)
            return glm::normalize(keys.front().value);
        if (time >= keys.back().time)
            return glm::normalize(keys.back().value);

        auto it = std::upper_bound(keys.begin(), keys.end(), time,
            [](float t, const DMesh::AnimQuatKey& key) { return t < key.time; });
        const size_t idx1 = static_cast<size_t>(std::distance(keys.begin(), it));
        const size_t idx0 = idx1 - 1;
        const float dt = keys[idx1].time - keys[idx0].time;
        const float alpha = dt > 1e-6f ? std::clamp((time - keys[idx0].time) / dt, 0.0f, 1.0f) : 0.0f;
        glm::quat q0 = glm::normalize(keys[idx0].value);
        glm::quat q1 = glm::normalize(keys[idx1].value);
        if (glm::dot(q0, q1) < 0.0f)
            q1 = -q1;
        return glm::normalize(glm::slerp(q0, q1, alpha));
    }
}

void DMeshAnimator::SetModel(const DMeshModel* model)
{
    m_Model = model;
    m_CurrentClipIndex = -1;
    m_CurrentClipName.clear();
    m_Time = 0.0f;
    m_Playing = false;
    m_CrossfadeDuration = 0.0f;
    m_CrossfadeElapsed = 0.0f;
    ResetToRestPose();
}

bool DMeshAnimator::HasClip(const std::string& clipName) const
{
    return m_Model && m_Model->FindAnimClip(clipName) != nullptr;
}

bool DMeshAnimator::Play(const std::string& clipName, bool loop,
                         float crossfadeDuration, float speed)
{
    if (!m_Model || !m_Model->IsAnimated())
        return false;

    const auto& clips = m_Model->GetAnimClips();
    int found = -1;
    for (size_t i = 0; i < clips.size(); ++i)
    {
        if (clips[i].name == clipName)
        {
            found = static_cast<int>(i);
            break;
        }
    }
    if (found < 0)
        return false;

    if (crossfadeDuration > 0.0f && !m_CurrentPose.empty())
    {
        m_BlendStartPose = m_CurrentPose;
        m_CrossfadeDuration = crossfadeDuration;
        m_CrossfadeElapsed = 0.0f;
    }
    else
    {
        m_BlendStartPose.clear();
        m_CrossfadeDuration = 0.0f;
        m_CrossfadeElapsed = 0.0f;
    }

    m_CurrentClipIndex = found;
    m_CurrentClipName = clips[static_cast<size_t>(found)].name;
    m_Time = 0.0f;
    m_Looping = loop;
    m_Speed = speed;
    m_Playing = true;
    Update(0.0f);
    return true;
}

void DMeshAnimator::Stop()
{
    m_Playing = false;
    m_CurrentClipIndex = -1;
    m_CurrentClipName.clear();
    m_Time = 0.0f;
    m_CrossfadeDuration = 0.0f;
    m_CrossfadeElapsed = 0.0f;
    ResetToRestPose();
}

void DMeshAnimator::Update(float dt)
{
    if (!m_Model || m_Model->GetAnimNodes().empty())
        return;

    if (m_CurrentClipIndex < 0 ||
        static_cast<size_t>(m_CurrentClipIndex) >= m_Model->GetAnimClips().size())
    {
        ResetToRestPose();
        return;
    }

    const auto& clip = m_Model->GetAnimClips()[static_cast<size_t>(m_CurrentClipIndex)];
    if (m_Playing && dt > 0.0f)
    {
        m_Time += dt * m_Speed;
        if (clip.duration > 1e-6f)
        {
            if (m_Looping)
            {
                m_Time = std::fmod(m_Time, clip.duration);
                if (m_Time < 0.0f)
                    m_Time += clip.duration;
            }
            else if (m_Time >= clip.duration)
            {
                m_Time = clip.duration;
                m_Playing = false;
            }
        }
        else
        {
            m_Time = 0.0f;
            if (!m_Looping)
                m_Playing = false;
        }
    }

    SampleClipPose(m_CurrentClipIndex, m_Time, m_CurrentPose);

    if (m_CrossfadeDuration > 0.0f && m_BlendStartPose.size() == m_CurrentPose.size())
    {
        m_CrossfadeElapsed += std::max(0.0f, dt);
        const float alpha = std::clamp(m_CrossfadeElapsed / m_CrossfadeDuration, 0.0f, 1.0f);
        if (alpha >= 1.0f)
        {
            m_CrossfadeDuration = 0.0f;
            m_BlendStartPose.clear();
        }
        else
        {
            for (size_t i = 0; i < m_CurrentPose.size(); ++i)
            {
                m_CurrentPose[i].position = glm::mix(m_BlendStartPose[i].position,
                                                     m_CurrentPose[i].position, alpha);
                glm::quat q0 = glm::normalize(m_BlendStartPose[i].rotation);
                glm::quat q1 = glm::normalize(m_CurrentPose[i].rotation);
                if (glm::dot(q0, q1) < 0.0f)
                    q1 = -q1;
                m_CurrentPose[i].rotation = glm::normalize(glm::slerp(q0, q1, alpha));
                m_CurrentPose[i].scale = glm::mix(m_BlendStartPose[i].scale,
                                                  m_CurrentPose[i].scale, alpha);
            }
        }
    }

    RebuildWorldTransforms(m_CurrentPose);
}

glm::mat4 DMeshAnimator::GetNodeWorldTransform(const std::string& nodeName) const
{
    if (!m_Model)
        return glm::mat4(1.0f);
    const auto& nodes = m_Model->GetAnimNodes();
    for (size_t i = 0; i < nodes.size() && i < m_WorldTransforms.size(); ++i)
    {
        if (nodes[i].name == nodeName)
            return m_WorldTransforms[i];
    }
    return glm::mat4(1.0f);
}

void DMeshAnimator::ResetToRestPose()
{
    if (!m_Model)
    {
        m_CurrentPose.clear();
        m_WorldTransforms.clear();
        return;
    }

    const auto& nodes = m_Model->GetAnimNodes();
    m_CurrentPose.resize(nodes.size());
    for (size_t i = 0; i < nodes.size(); ++i)
    {
        m_CurrentPose[i].position = nodes[i].restPosition;
        m_CurrentPose[i].rotation = nodes[i].restRotation;
        m_CurrentPose[i].scale = nodes[i].restScale;
    }
    RebuildWorldTransforms(m_CurrentPose);
}

void DMeshAnimator::SampleClipPose(int clipIndex, float time, std::vector<NodePose>& outPose) const
{
    const auto& nodes = m_Model->GetAnimNodes();
    outPose.resize(nodes.size());
    for (size_t i = 0; i < nodes.size(); ++i)
    {
        outPose[i].position = nodes[i].restPosition;
        outPose[i].rotation = nodes[i].restRotation;
        outPose[i].scale = nodes[i].restScale;
    }

    const auto& clip = m_Model->GetAnimClips()[static_cast<size_t>(clipIndex)];
    for (const auto& track : clip.tracks)
    {
        if (track.nodeIndex < 0 || static_cast<size_t>(track.nodeIndex) >= outPose.size())
            continue;
        auto& pose = outPose[static_cast<size_t>(track.nodeIndex)];
        const auto& rest = nodes[static_cast<size_t>(track.nodeIndex)];
        pose.position = SampleVec3Keys(track.positionKeys, time, rest.restPosition);
        pose.rotation = SampleQuatKeys(track.rotationKeys, time, rest.restRotation);
        pose.scale = SampleVec3Keys(track.scaleKeys, time, rest.restScale);
    }
}

void DMeshAnimator::RebuildWorldTransforms(const std::vector<NodePose>& pose)
{
    if (!m_Model)
        return;
    const auto& nodes = m_Model->GetAnimNodes();
    m_WorldTransforms.assign(nodes.size(), glm::mat4(1.0f));
    for (size_t i = 0; i < nodes.size(); ++i)
    {
        const glm::mat4 local = glm::translate(glm::mat4(1.0f), pose[i].position) *
                                glm::mat4_cast(glm::normalize(pose[i].rotation)) *
                                glm::scale(glm::mat4(1.0f), pose[i].scale);
        const int32_t parent = nodes[i].parentIndex;
        if (parent >= 0 && static_cast<size_t>(parent) < i)
            m_WorldTransforms[i] = m_WorldTransforms[static_cast<size_t>(parent)] * local;
        else
            m_WorldTransforms[i] = local;
    }
}
