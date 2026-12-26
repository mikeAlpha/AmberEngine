#include "MineLevel.h"
#include "Assets/DMeshLoader.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace
{
    struct WorldMeshFootprint
    {
        std::vector<glm::vec2> points;
        float minY = 0.0f;
        float maxY = 0.0f;
    };

    float Cross2D(const glm::vec2& origin, const glm::vec2& a, const glm::vec2& b)
    {
        const glm::vec2 edgeA = a - origin;
        const glm::vec2 edgeB = b - origin;
        return edgeA.x * edgeB.y - edgeA.y * edgeB.x;
    }

    std::vector<glm::vec2> BuildConvexHull(std::vector<glm::vec2> points)
    {
        std::sort(points.begin(), points.end(), [](const glm::vec2& a, const glm::vec2& b) {
            return a.x < b.x || (a.x == b.x && a.y < b.y);
        });
        points.erase(std::unique(points.begin(), points.end(), [](const glm::vec2& a, const glm::vec2& b) {
            const glm::vec2 delta = a - b;
            return glm::dot(delta, delta) <= 1e-12f;
        }), points.end());
        if (points.size() < 3)
            return {};

        std::vector<glm::vec2> hull;
        hull.reserve(points.size() * 2);
        for (const auto& point : points)
        {
            while (hull.size() >= 2 &&
                   Cross2D(hull[hull.size() - 2], hull.back(), point) <= 1e-6f)
                hull.pop_back();
            hull.push_back(point);
        }

        const size_t lowerSize = hull.size();
        for (auto it = points.rbegin() + 1; it != points.rend(); ++it)
        {
            while (hull.size() > lowerSize &&
                   Cross2D(hull[hull.size() - 2], hull.back(), *it) <= 1e-6f)
                hull.pop_back();
            hull.push_back(*it);
        }
        hull.pop_back();
        return hull.size() >= 3 ? hull : std::vector<glm::vec2>{};
    }

    bool BuildWorldMeshFootprints(const SceneObject& object,
                                  std::vector<WorldMeshFootprint>& outFootprints)
    {
        const auto* render = object.GetComponent<RenderComponent>();
        const auto* transform = object.GetComponent<TransformComponent>();
        if (!render || !render->DMeshPtr || !transform ||
            render->DMeshPtr->GetColliderPieces().empty())
            return false;

        const DMeshModel& model = *render->DMeshPtr;
        const glm::mat4 matrix = transform->GetTransform();
        outFootprints.clear();
        outFootprints.reserve(model.GetColliderPieces().size());
        for (const DMeshColliderPiece& piece : model.GetColliderPieces())
        {
            if (!piece.blocksPlayer)
                continue;
            WorldMeshFootprint footprint;
            std::vector<glm::vec2> projectedPoints;
            projectedPoints.reserve(piece.points.size() * 2);
            footprint.minY = std::numeric_limits<float>::max();
            footprint.maxY = std::numeric_limits<float>::lowest();
            for (const glm::vec2& point : piece.points)
            {
                for (float y : { piece.minY, piece.maxY })
                {
                    const glm::vec4 world = matrix * glm::vec4(point.x, y, point.y, 1.0f);
                    projectedPoints.emplace_back(world.x, world.z);
                    footprint.minY = std::min(footprint.minY, world.y);
                    footprint.maxY = std::max(footprint.maxY, world.y);
                }
            }

            footprint.points = BuildConvexHull(std::move(projectedPoints));
            if (footprint.points.size() >= 3)
                outFootprints.push_back(std::move(footprint));
        }

        return !outFootprints.empty();
    }

    bool IsUpright(const TransformComponent& transform)
    {
        return std::fabs(transform.Rotation.x) <= 1e-5f &&
               std::fabs(transform.Rotation.z) <= 1e-5f;
    }

    glm::vec2 TransformFootprintPoint(const glm::vec2& point,
                                      const glm::mat4& matrix)
    {
        const glm::vec4 world = matrix * glm::vec4(point.x, 0.0f, point.y, 1.0f);
        return { world.x, world.z };
    }

    float PieceOrientation(const DMeshColliderPiece& piece, const glm::mat4& matrix)
    {
        float signedArea = 0.0f;
        for (size_t i = 0; i < piece.points.size(); ++i)
        {
            const glm::vec2 a = TransformFootprintPoint(piece.points[i], matrix);
            const glm::vec2 b = TransformFootprintPoint(
                piece.points[(i + 1) % piece.points.size()], matrix);
            signedArea += a.x * b.y - a.y * b.x;
        }
        return signedArea < 0.0f ? -1.0f : 1.0f;
    }

    bool PieceIntersectsCircle(const DMeshColliderPiece& piece, const glm::mat4& matrix,
                               const glm::vec2& center, float radius)
    {
        bool inside = true;
        const float radiusSquared = radius * radius;
        const float orientation = PieceOrientation(piece, matrix);
        for (size_t i = 0; i < piece.points.size(); ++i)
        {
            const glm::vec2 a = TransformFootprintPoint(piece.points[i], matrix);
            const glm::vec2 b = TransformFootprintPoint(
                piece.points[(i + 1) % piece.points.size()], matrix);
            const glm::vec2 edge = b - a;
            const glm::vec2 toCenter = center - a;
            if ((edge.x * toCenter.y - edge.y * toCenter.x) * orientation < 0.0f)
                inside = false;

            const float edgeLengthSquared = glm::dot(edge, edge);
            const float t = edgeLengthSquared > 1e-12f
                ? glm::clamp(glm::dot(toCenter, edge) / edgeLengthSquared, 0.0f, 1.0f)
                : 0.0f;
            const glm::vec2 difference = center - (a + edge * t);
            if (glm::dot(difference, difference) <= radiusSquared)
                return true;
        }
        return inside;
    }

    bool PieceIntersectsRay(const DMeshColliderPiece& piece, const glm::mat4& matrix,
                            float minY, float maxY, const glm::vec3& origin,
                            const glm::vec3& direction, float maxDistance,
                            float& outDistance)
    {
        float enter = 0.0f;
        float exit = maxDistance;
        constexpr float epsilon = 1e-6f;
        const float orientation = PieceOrientation(piece, matrix);

        for (size_t i = 0; i < piece.points.size(); ++i)
        {
            const glm::vec2 a = TransformFootprintPoint(piece.points[i], matrix);
            const glm::vec2 b = TransformFootprintPoint(
                piece.points[(i + 1) % piece.points.size()], matrix);
            const glm::vec2 edge = b - a;
            const glm::vec2 originOffset(origin.x - a.x, origin.z - a.y);
            const glm::vec2 rayDirection(direction.x, direction.z);
            const float startSide =
                (edge.x * originOffset.y - edge.y * originOffset.x) * orientation;
            const float sideRate =
                (edge.x * rayDirection.y - edge.y * rayDirection.x) * orientation;
            if (std::fabs(sideRate) <= epsilon)
            {
                if (startSide < 0.0f)
                    return false;
                continue;
            }

            const float crossing = -startSide / sideRate;
            if (sideRate > 0.0f)
                enter = std::max(enter, crossing);
            else
                exit = std::min(exit, crossing);
            if (enter > exit)
                return false;
        }

        if (std::fabs(direction.y) <= epsilon)
        {
            if (origin.y < minY || origin.y > maxY)
                return false;
        }
        else
        {
            float nearY = (minY - origin.y) / direction.y;
            float farY = (maxY - origin.y) / direction.y;
            if (nearY > farY)
                std::swap(nearY, farY);
            enter = std::max(enter, nearY);
            exit = std::min(exit, farY);
            if (enter > exit)
                return false;
        }

        if (exit < 0.0f || enter > maxDistance)
            return false;
        outDistance = std::max(enter, 0.0f);
        return true;
    }

    bool CircleIntersectsFootprint(const std::vector<glm::vec2>& polygon,
                                   const glm::vec2& center, float radius)
    {
        bool inside = true;
        float radiusSquared = radius * radius;
        for (size_t i = 0; i < polygon.size(); ++i)
        {
            const glm::vec2& a = polygon[i];
            const glm::vec2& b = polygon[(i + 1) % polygon.size()];
            const glm::vec2 edge = b - a;
            const glm::vec2 toCenter = center - a;
            if (edge.x * toCenter.y - edge.y * toCenter.x < 0.0f)
                inside = false;

            const float edgeLengthSquared = glm::dot(edge, edge);
            const float t = edgeLengthSquared > 1e-12f
                ? glm::clamp(glm::dot(toCenter, edge) / edgeLengthSquared, 0.0f, 1.0f)
                : 0.0f;
            const glm::vec2 closest = a + edge * t;
            const glm::vec2 difference = center - closest;
            if (glm::dot(difference, difference) <= radiusSquared)
                return true;
        }
        return inside;
    }

    bool FootprintIntersectsRay(const WorldMeshFootprint& footprint,
                                const glm::vec3& origin, const glm::vec3& direction,
                                float maxDistance, float& outDistance)
    {
        float enter = 0.0f;
        float exit = maxDistance;
        constexpr float epsilon = 1e-6f;

        for (size_t i = 0; i < footprint.points.size(); ++i)
        {
            const glm::vec2& a = footprint.points[i];
            const glm::vec2 edge = footprint.points[(i + 1) % footprint.points.size()] - a;
            const glm::vec2 originOffset(origin.x - a.x, origin.z - a.y);
            const glm::vec2 rayDirection(direction.x, direction.z);
            const float startSide = edge.x * originOffset.y - edge.y * originOffset.x;
            const float sideRate = edge.x * rayDirection.y - edge.y * rayDirection.x;
            if (std::fabs(sideRate) <= epsilon)
            {
                if (startSide < 0.0f)
                    return false;
                continue;
            }

            const float crossing = -startSide / sideRate;
            if (sideRate > 0.0f)
                enter = std::max(enter, crossing);
            else
                exit = std::min(exit, crossing);
            if (enter > exit)
                return false;
        }

        if (std::fabs(direction.y) <= epsilon)
        {
            if (origin.y < footprint.minY || origin.y > footprint.maxY)
                return false;
        }
        else
        {
            float nearY = (footprint.minY - origin.y) / direction.y;
            float farY = (footprint.maxY - origin.y) / direction.y;
            if (nearY > farY)
                std::swap(nearY, farY);
            enter = std::max(enter, nearY);
            exit = std::min(exit, farY);
            if (enter > exit)
                return false;
        }

        if (exit < 0.0f || enter > maxDistance)
            return false;
        outDistance = std::max(enter, 0.0f);
        return true;
    }

    bool ColliderIntersectsCircle(const SceneObject& object, const ColliderComponent& collider,
                                  const glm::vec3& position, float radius, float height)
    {
        if (collider.shape != ColliderShape::MeshFootprint)
            return collider.bounds.IntersectsCircleXZ(position, radius);

        const auto* render = object.GetComponent<RenderComponent>();
        const auto* transform = object.GetComponent<TransformComponent>();
        if (!render || !render->DMeshPtr || !transform)
            return false;
        if (IsUpright(*transform))
        {
            const glm::mat4 matrix = transform->GetTransform();
            for (const DMeshColliderPiece& piece : render->DMeshPtr->GetColliderPieces())
            {
                if (!piece.blocksPlayer)
                    continue;
                float minY = transform->Position.y + transform->Scale.y * piece.minY;
                float maxY = transform->Position.y + transform->Scale.y * piece.maxY;
                if (minY > maxY)
                    std::swap(minY, maxY);
                if (maxY >= position.y && minY <= position.y + height &&
                    PieceIntersectsCircle(piece, matrix, { position.x, position.z }, radius))
                    return true;
            }
            return false;
        }

        std::vector<WorldMeshFootprint> footprints;
        if (!BuildWorldMeshFootprints(object, footprints))
            return false;
        const float playerTop = position.y + height;
        for (const WorldMeshFootprint& footprint : footprints)
        {
            if (footprint.maxY >= position.y && footprint.minY <= playerTop &&
                CircleIntersectsFootprint(footprint.points, { position.x, position.z }, radius))
                return true;
        }
        return false;
    }

    bool ColliderIntersectsRay(const SceneObject& object, const ColliderComponent& collider,
                               const glm::vec3& origin, const glm::vec3& direction,
                               float maxDistance, float& outDistance)
    {
        if (collider.shape != ColliderShape::MeshFootprint)
            return collider.bounds.IntersectsRay(origin, direction, maxDistance, outDistance);

        const auto* render = object.GetComponent<RenderComponent>();
        const auto* transform = object.GetComponent<TransformComponent>();
        if (!render || !render->DMeshPtr || !transform)
            return false;
        if (IsUpright(*transform))
        {
            const glm::mat4 matrix = transform->GetTransform();
            for (const DMeshColliderPiece& piece : render->DMeshPtr->GetColliderPieces())
            {
                if (!piece.blocksPlayer)
                    continue;
                float minY = transform->Position.y + transform->Scale.y * piece.minY;
                float maxY = transform->Position.y + transform->Scale.y * piece.maxY;
                if (minY > maxY)
                    std::swap(minY, maxY);
                if (PieceIntersectsRay(piece, matrix, minY, maxY, origin, direction,
                                       maxDistance, outDistance))
                    return true;
            }
            return false;
        }

        std::vector<WorldMeshFootprint> footprints;
        if (!BuildWorldMeshFootprints(object, footprints))
            return false;
        for (const WorldMeshFootprint& footprint : footprints)
            if (FootprintIntersectsRay(footprint, origin, direction, maxDistance, outDistance))
                return true;
        return false;
    }
}

glm::vec3 MineLevel::ResolveCircleCollision(const glm::vec3& currentPos, const glm::vec3& desiredPos,
                                           float radius, float height, bool doorClosed) const
{
    auto collides = [&](const glm::vec3& p) -> bool {
        for (const auto& object : m_Scene.GetObjects())
        {
            const auto* collider = object->GetComponent<ColliderComponent>();
            const auto* mineCollider = object->GetComponent<MineColliderComponent>();
            if (collider && collider->blocksPlayer &&
                (!mineCollider || !mineCollider->onlyWhenElevatorDoorClosed || doorClosed))
            {
                if (ColliderIntersectsCircle(*object, *collider, p, radius, height))
                    return true;
            }

            const auto* ore = object->GetComponent<MineOreComponent>();
            if (ore && !ore->depleted && ore->collider.IntersectsCircleXZ(p, radius))
                return true;
        }
        return false;
    };

    glm::vec3 result = currentPos;
    glm::vec3 tryX = { desiredPos.x, desiredPos.y, currentPos.z };
    if (!collides(tryX))
        result.x = desiredPos.x;

    glm::vec3 tryZ = { result.x, desiredPos.y, desiredPos.z };
    if (!collides(tryZ))
        result.z = desiredPos.z;

    return result;
}

bool MineLevel::HasLineOfSight(const glm::vec3& from, const glm::vec3& to) const
{
    glm::vec3 delta = to - from;
    float dist = glm::length(delta);
    if (dist < 0.05f) return true;
    glm::vec3 dir = delta / dist;
    float hitT = 0.0f;
    for (const auto& object : m_Scene.GetObjects())
    {
        const auto* collider = object->GetComponent<ColliderComponent>();
        if (collider && collider->blocksLineOfSight &&
            ColliderIntersectsRay(*object, *collider, from, dir, dist, hitT))
            return false;
    }
    return true;
}

bool MineLevel::RaycastOre(const glm::vec3& origin, const glm::vec3& dir, float maxDist, int& outOreIndex, float& outHitDist) const
{
    outOreIndex = -1;
    outHitDist = FLT_MAX;
    for (size_t i = 0; i < m_OreObjects.size(); ++i)
    {
        const auto* ore = m_OreObjects[i]->GetComponent<MineOreComponent>();
        if (ore->depleted) continue;
        float t = 0.0f;
        if (ore->collider.IntersectsRay(origin, dir, maxDist, t) && t < outHitDist)
        {
            outHitDist = t;
            outOreIndex = static_cast<int>(i);
        }
    }
    // Check if a wall blocks the ore closer than hitDist
    if (outOreIndex >= 0)
    {
        float wt = 0.0f;
        for (const auto& object : m_Scene.GetObjects())
        {
            const auto* collider = object->GetComponent<ColliderComponent>();
            if (collider && collider->blocksLineOfSight &&
                ColliderIntersectsRay(*object, *collider, origin, dir, outHitDist, wt))
            {
                outOreIndex = -1;
                return false;
            }
        }
        return true;
    }
    return false;
}

