#include "LavaEngine/built-ins/resource/Mesh/Mesh.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace LavaEngine
{
    namespace
    {
        struct Vec3
        {
            double x = 0.0;
            double y = 0.0;
            double z = 0.0;
        };

        Vec3 operator+(const Vec3& lhs, const Vec3& rhs)
        {
            return {lhs.x + rhs.x, lhs.y + rhs.y, lhs.z + rhs.z};
        }

        Vec3 operator-(const Vec3& lhs, const Vec3& rhs)
        {
            return {lhs.x - rhs.x, lhs.y - rhs.y, lhs.z - rhs.z};
        }

        Vec3 operator*(const Vec3& value, double scalar)
        {
            return {value.x * scalar, value.y * scalar, value.z * scalar};
        }

        double dot(const Vec3& lhs, const Vec3& rhs)
        {
            return lhs.x * rhs.x + lhs.y * rhs.y + lhs.z * rhs.z;
        }

        Vec3 cross(const Vec3& lhs, const Vec3& rhs)
        {
            return {
                lhs.y * rhs.z - lhs.z * rhs.y,
                lhs.z * rhs.x - lhs.x * rhs.z,
                lhs.x * rhs.y - lhs.y * rhs.x
            };
        }

        double lengthSquared(const Vec3& value)
        {
            return dot(value, value);
        }

        // Symmetric 4x4 quadric stored as its 10 unique coefficients.
        struct Quadric
        {
            double aa = 0.0;
            double ab = 0.0;
            double ac = 0.0;
            double ad = 0.0;
            double bb = 0.0;
            double bc = 0.0;
            double bd = 0.0;
            double cc = 0.0;
            double cd = 0.0;
            double dd = 0.0;

            static Quadric plane(const Vec3& normal, double distance)
            {
                Quadric quadric;

                quadric.aa = normal.x * normal.x;
                quadric.ab = normal.x * normal.y;
                quadric.ac = normal.x * normal.z;
                quadric.ad = normal.x * distance;

                quadric.bb = normal.y * normal.y;
                quadric.bc = normal.y * normal.z;
                quadric.bd = normal.y * distance;

                quadric.cc = normal.z * normal.z;
                quadric.cd = normal.z * distance;

                quadric.dd = distance * distance;

                return quadric;
            }

            void add(const Quadric& other, double weight = 1.0)
            {
                aa += other.aa * weight;
                ab += other.ab * weight;
                ac += other.ac * weight;
                ad += other.ad * weight;
                bb += other.bb * weight;
                bc += other.bc * weight;
                bd += other.bd * weight;
                cc += other.cc * weight;
                cd += other.cd * weight;
                dd += other.dd * weight;
            }

            double evaluate(const Vec3& point) const
            {
                return aa * point.x * point.x
                    + 2.0 * ab * point.x * point.y
                    + 2.0 * ac * point.x * point.z
                    + 2.0 * ad * point.x
                    + bb * point.y * point.y
                    + 2.0 * bc * point.y * point.z
                    + 2.0 * bd * point.y
                    + cc * point.z * point.z
                    + 2.0 * cd * point.z
                    + dd;
            }

            bool optimal(Vec3& result) const
            {
                const double determinant =
                    aa * (bb * cc - bc * bc)
                    - ab * (ab * cc - bc * ac)
                    + ac * (ab * bc - bb * ac);

                if (std::abs(determinant) < 1.0e-12)
                    return false;

                const double rb = -bd;
                const double rc = -cd;

                const double xNumerator =
                    (-ad) * (bb * cc - bc * bc)
                    - ab * (rb * cc - bc * rc)
                    + ac * (rb * bc - bb * rc);

                const double yNumerator =
                    aa * (rb * cc - bc * rc)
                    + ad * (ab * cc - bc * ac)
                    + ac * (ab * rc - rb * ac);

                const double zNumerator =
                    aa * (bb * rc - rb * bc)
                    - ab * (ab * rc - rb * ac)
                    + (-ad) * (ab * bc - bb * ac);

                const Vec3 point{
                    xNumerator / determinant,
                    yNumerator / determinant,
                    zNumerator / determinant
                };

                if (!std::isfinite(point.x)
                    || !std::isfinite(point.y)
                    || !std::isfinite(point.z))
                {
                    return false;
                }

                result = point;
                return true;
            }
        };

        struct Triangle
        {
            VertexIndex vertices[3]{};
            Vec3 normal{};
            bool alive = true;
        };

        struct Edge
        {
            double cost = 0.0;
            VertexIndex a = 0;
            VertexIndex b = 0;
            Vec3 target{};
            std::uint32_t versionA = 0;
            std::uint32_t versionB = 0;
            std::uint64_t sequence = 0;
        };

        struct PositionKey
        {
            std::uint32_t x = 0;
            std::uint32_t y = 0;
            std::uint32_t z = 0;

            bool operator==(const PositionKey&) const = default;
        };

        struct PositionKeyHash
        {
            std::size_t operator()(const PositionKey& key) const
            {
                std::size_t hash = key.x;

                hash ^= static_cast<std::size_t>(key.y)
                    + 0x9e3779b97f4a7c15ULL
                    + (hash << 6)
                    + (hash >> 2);

                hash ^= static_cast<std::size_t>(key.z)
                    + 0x9e3779b97f4a7c15ULL
                    + (hash << 6)
                    + (hash >> 2);

                return hash;
            }
        };

        PositionKey positionKey(const Vec3& position)
        {
            float x = static_cast<float>(position.x);
            float y = static_cast<float>(position.y);
            float z = static_cast<float>(position.z);

            // Collapse negative zero so identical positions hash equally.
            if (x == 0.0f)
                x = 0.0f;
            if (y == 0.0f)
                y = 0.0f;
            if (z == 0.0f)
                z = 0.0f;

            PositionKey key;
            std::memcpy(&key.x, &x, sizeof(key.x));
            std::memcpy(&key.y, &y, sizeof(key.y));
            std::memcpy(&key.z, &z, sizeof(key.z));

            return key;
        }

        struct EdgeGreater
        {
            bool operator()(const Edge& lhs, const Edge& rhs) const
            {
                if (lhs.cost != rhs.cost)
                    return lhs.cost > rhs.cost;

                return lhs.sequence > rhs.sequence;
            }
        };

        std::uint64_t edgeKey(VertexIndex a, VertexIndex b)
        {
            if (a > b)
                std::swap(a, b);

            return (static_cast<std::uint64_t>(a) << 32)
                | static_cast<std::uint64_t>(b);
        }

        float readFloat(const std::byte* data)
        {
            float value = 0.0f;
            std::memcpy(&value, data, sizeof(value));
            return value;
        }

        void writeFloat(std::byte* data, double value)
        {
            const float converted = static_cast<float>(value);
            std::memcpy(data, &converted, sizeof(converted));
        }

        Vec3 readPosition(
            const std::byte* vertex,
            std::size_t positionOffset
        )
        {
            const std::byte* data = vertex + positionOffset;

            return {
                readFloat(data),
                readFloat(data + sizeof(float)),
                readFloat(data + 2 * sizeof(float))
            };
        }

        void writePosition(
            std::byte* vertex,
            std::size_t positionOffset,
            const Vec3& position
        )
        {
            std::byte* data = vertex + positionOffset;

            writeFloat(data, position.x);
            writeFloat(data + sizeof(float), position.y);
            writeFloat(data + 2 * sizeof(float), position.z);
        }

        // Attributes are blended component-wise as 4-byte floats. The
        // position is overwritten afterwards with the collapsed position.
        void blendVertex(
            std::byte* destination,
            const std::byte* from,
            const std::byte* to,
            std::size_t stride,
            double t
        )
        {
            const std::size_t componentCount = stride / sizeof(float);

            for (std::size_t i = 0; i < componentCount; ++i)
            {
                const std::size_t offset = i * sizeof(float);

                const double a =
                    static_cast<double>(readFloat(from + offset));
                const double b =
                    static_cast<double>(readFloat(to + offset));

                writeFloat(destination + offset, a + (b - a) * t);
            }

            for (std::size_t offset = componentCount * sizeof(float);
                 offset < stride;
                 ++offset)
            {
                destination[offset] = from[offset];
            }
        }

        Edge makeEdge(
            VertexIndex a,
            VertexIndex b,
            const std::vector<Quadric>& quadrics,
            const std::vector<Vec3>& positions,
            const std::vector<std::uint32_t>& versions,
            std::uint64_t sequence
        )
        {
            Quadric quadric = quadrics[a];
            quadric.add(quadrics[b]);

            const Vec3 midpoint{
                (positions[a].x + positions[b].x) * 0.5,
                (positions[a].y + positions[b].y) * 0.5,
                (positions[a].z + positions[b].z) * 0.5
            };

            Vec3 target = midpoint;
            double cost = quadric.evaluate(midpoint);

            Vec3 candidate;

            if (quadric.optimal(candidate))
            {
                const double candidateCost = quadric.evaluate(candidate);

                if (candidateCost < cost)
                {
                    cost = candidateCost;
                    target = candidate;
                }
            }

            const double costA = quadric.evaluate(positions[a]);

            if (costA < cost)
            {
                cost = costA;
                target = positions[a];
            }

            const double costB = quadric.evaluate(positions[b]);

            if (costB < cost)
            {
                cost = costB;
                target = positions[b];
            }

            if (!std::isfinite(cost))
                cost = std::numeric_limits<double>::max();

            if (cost < 0.0)
                cost = 0.0;

            return Edge{
                cost,
                a,
                b,
                target,
                versions[a],
                versions[b],
                sequence
            };
        }
    }

    void Mesh::setVertices(
        const void* vertices,
        std::size_t count,
        std::size_t stride
    )
    {
        if (count > 0 && stride == 0)
            throw std::invalid_argument("Mesh vertex stride must be non-zero");

        if (count > 0 && count > std::numeric_limits<std::size_t>::max() / stride)
            throw std::length_error("Mesh vertex data is too large");

        if (count == 0)
        {
            m_vertices.clear();
            m_vertexStride = 0;
            clearLods();
            invalidateGpu();
            return;
        }

        if (!vertices)
            throw std::invalid_argument(
                "Mesh vertex data must not be null"
            );

        const std::size_t bytes = count * stride;

        m_vertices.resize(bytes);

        std::memcpy(m_vertices.data(), vertices, bytes);

        m_vertexStride = stride;

        clearLods();

        invalidateGpu();
    }

    void Mesh::setIndices(std::vector<VertexIndex>&& indices)
    {
        m_indices = std::move(indices);
        clearLods();
        invalidateGpu();
    }

    void Mesh::setIndices(std::span<const VertexIndex> indices)
    {
        m_indices.assign(indices.begin(), indices.end());
        clearLods();
        invalidateGpu();
    }

    void Mesh::clear()
    {
        m_vertices.clear();
        m_indices.clear();
        m_vertexStride = 0;
        clearLods();
        releaseGpu();
    }

    bool Mesh::simplifyImpl(
        float targetDetail,
        std::size_t positionOffset
    )
    {
        if (!(targetDetail > 0.0f) || targetDetail > 1.0f)
        {
            throw std::invalid_argument(
                "Mesh::simplify: detail must be in (0, 1]"
            );
        }

        const std::size_t stride = m_vertexStride;
        std::size_t totalVertices = vertexCount();

        if (stride == 0 || totalVertices < 3)
            return false;

        if (positionOffset + 3 * sizeof(float) > stride)
        {
            throw std::invalid_argument(
                "Mesh::simplify: position does not fit in the vertex stride"
            );
        }

        if (!m_indices.empty() && m_indices.size() % 3 != 0)
        {
            throw std::invalid_argument(
                "Mesh::simplify: index count must be a multiple of 3"
            );
        }

        if (targetDetail >= 1.0f)
            return true;

        std::vector<VertexIndex> sourceIndices;

        if (m_indices.empty())
        {
            sourceIndices.resize((totalVertices / 3) * 3);

            for (std::size_t i = 0; i < sourceIndices.size(); ++i)
                sourceIndices[i] = static_cast<VertexIndex>(i);
        }
        else
        {
            sourceIndices = m_indices;
        }

        for (VertexIndex index : sourceIndices)
        {
            if (index >= totalVertices)
            {
                throw std::invalid_argument(
                    "Mesh::simplify: index is out of range"
                );
            }
        }

        std::vector<std::byte> workVertices = m_vertices;

        // Non-indexed geometry duplicates vertices per face, so weld equal
        // positions first or the mesh has no shared edges to collapse.
        if (m_indices.empty())
        {
            std::unordered_map<
                PositionKey,
                VertexIndex,
                PositionKeyHash
            > welded;

            std::vector<std::byte> packed;
            packed.reserve(m_vertices.size());

            std::vector<VertexIndex> remap(totalVertices);

            for (std::size_t i = 0; i < totalVertices; ++i)
            {
                const std::byte* vertex =
                    m_vertices.data() + i * stride;

                const auto [it, inserted] = welded.try_emplace(
                    positionKey(readPosition(vertex, positionOffset)),
                    static_cast<VertexIndex>(welded.size())
                );

                if (inserted)
                {
                    packed.insert(
                        packed.end(),
                        vertex,
                        vertex + stride
                    );
                }

                remap[i] = it->second;
            }

            for (VertexIndex& index : sourceIndices)
                index = remap[index];

            workVertices = std::move(packed);
            totalVertices = welded.size();
        }

        std::vector<Triangle> triangles;
        triangles.reserve(sourceIndices.size() / 3);

        for (std::size_t i = 0; i + 2 < sourceIndices.size(); i += 3)
        {
            Triangle triangle;
            triangle.vertices[0] = sourceIndices[i];
            triangle.vertices[1] = sourceIndices[i + 1];
            triangle.vertices[2] = sourceIndices[i + 2];

            if (triangle.vertices[0] == triangle.vertices[1]
                || triangle.vertices[1] == triangle.vertices[2]
                || triangle.vertices[0] == triangle.vertices[2])
            {
                continue;
            }

            triangles.push_back(triangle);
        }

        if (triangles.size() <= 1)
            return false;

        std::vector<Vec3> positions(totalVertices);

        for (std::size_t i = 0; i < totalVertices; ++i)
        {
            positions[i] = readPosition(
                workVertices.data() + i * stride,
                positionOffset
            );
        }

        std::vector<Quadric> quadrics(totalVertices);

        for (Triangle& triangle : triangles)
        {
            const Vec3& p0 = positions[triangle.vertices[0]];
            const Vec3& p1 = positions[triangle.vertices[1]];
            const Vec3& p2 = positions[triangle.vertices[2]];

            Vec3 normal = cross(p1 - p0, p2 - p0);
            const double normalLengthSquared = lengthSquared(normal);

            if (normalLengthSquared <= 1.0e-24)
            {
                triangle.alive = false;
                continue;
            }

            normal = normal * (1.0 / std::sqrt(normalLengthSquared));
            triangle.normal = normal;

            const double distance = -dot(normal, p0);
            const Quadric quadric = Quadric::plane(normal, distance);

            for (VertexIndex index : triangle.vertices)
                quadrics[index].add(quadric);
        }

        std::unordered_map<std::uint64_t, int> edgeUse;
        edgeUse.reserve(triangles.size() * 3);

        for (const Triangle& triangle : triangles)
        {
            if (!triangle.alive)
                continue;

            for (int i = 0; i < 3; ++i)
                ++edgeUse[edgeKey(
                    triangle.vertices[i],
                    triangle.vertices[(i + 1) % 3]
                )];
        }

        // Penalise collapsing boundary edges so open borders keep their shape.
        constexpr double boundaryWeight = 100.0;

        for (const Triangle& triangle : triangles)
        {
            if (!triangle.alive)
                continue;

            for (int i = 0; i < 3; ++i)
            {
                const VertexIndex a = triangle.vertices[i];
                const VertexIndex b = triangle.vertices[(i + 1) % 3];

                if (edgeUse[edgeKey(a, b)] != 1)
                    continue;

                const Vec3 edge = positions[b] - positions[a];
                Vec3 normal = cross(edge, triangle.normal);
                const double normalLengthSquared = lengthSquared(normal);

                if (normalLengthSquared <= 1.0e-24)
                    continue;

                normal = normal * (1.0 / std::sqrt(normalLengthSquared));

                const Quadric quadric = Quadric::plane(
                    normal,
                    -dot(normal, positions[a])
                );

                quadrics[a].add(quadric, boundaryWeight);
                quadrics[b].add(quadric, boundaryWeight);
            }
        }

        std::vector<std::vector<std::uint32_t>> vertexTriangles(
            totalVertices
        );

        for (std::size_t i = 0; i < triangles.size(); ++i)
        {
            if (!triangles[i].alive)
                continue;

            for (VertexIndex index : triangles[i].vertices)
                vertexTriangles[index].push_back(
                    static_cast<std::uint32_t>(i)
                );
        }

        std::size_t liveTriangles = 0;

        for (const Triangle& triangle : triangles)
        {
            if (triangle.alive)
                ++liveTriangles;
        }

        const std::size_t targetTriangles = std::max<std::size_t>(
            1,
            static_cast<std::size_t>(
                std::floor(
                    static_cast<double>(liveTriangles)
                    * static_cast<double>(targetDetail)
                )
            )
        );

        if (targetTriangles >= liveTriangles)
            return true;

        std::vector<std::uint32_t> versions(totalVertices, 0);
        std::vector<bool> removed(totalVertices, false);

        std::priority_queue<
            Edge,
            std::vector<Edge>,
            EdgeGreater
        > queue;

        std::unordered_set<std::uint64_t> seenEdges;
        seenEdges.reserve(liveTriangles * 3);

        std::uint64_t sequence = 0;

        for (const Triangle& triangle : triangles)
        {
            if (!triangle.alive)
                continue;

            for (int i = 0; i < 3; ++i)
            {
                const VertexIndex a = triangle.vertices[i];
                const VertexIndex b = triangle.vertices[(i + 1) % 3];

                if (!seenEdges.insert(edgeKey(a, b)).second)
                    continue;

                queue.push(makeEdge(
                    a,
                    b,
                    quadrics,
                    positions,
                    versions,
                    sequence++
                ));
            }
        }

        const auto collapse = [&](VertexIndex keeper,
                                  VertexIndex gone,
                                  const Vec3& targetPosition)
            -> std::size_t
        {
            const Vec3 keeperPosition = positions[keeper];
            const Vec3 gonePosition = positions[gone];

            const Vec3 direction = gonePosition - keeperPosition;
            const double directionLengthSquared =
                lengthSquared(direction);

            double t = 0.5;

            if (directionLengthSquared > 1.0e-24)
            {
                t = dot(
                    targetPosition - keeperPosition,
                    direction
                ) / directionLengthSquared;
            }

            t = std::clamp(t, 0.0, 1.0);

            std::byte* keeperBytes =
                workVertices.data() + keeper * stride;
            const std::byte* goneBytes =
                workVertices.data() + gone * stride;

            blendVertex(
                keeperBytes,
                keeperBytes,
                goneBytes,
                stride,
                t
            );

            writePosition(keeperBytes, positionOffset, targetPosition);

            positions[keeper] = targetPosition;
            quadrics[keeper].add(quadrics[gone]);

            ++versions[keeper];
            ++versions[gone];
            removed[gone] = true;

            std::vector<std::uint32_t> affected =
                vertexTriangles[keeper];

            affected.insert(
                affected.end(),
                vertexTriangles[gone].begin(),
                vertexTriangles[gone].end()
            );

            std::sort(affected.begin(), affected.end());
            affected.erase(
                std::unique(affected.begin(), affected.end()),
                affected.end()
            );

            vertexTriangles[keeper].clear();
            vertexTriangles[gone].clear();

            std::size_t removedTriangles = 0;

            for (std::uint32_t triangleIndex : affected)
            {
                Triangle& triangle = triangles[triangleIndex];

                if (!triangle.alive)
                    continue;

                for (VertexIndex& index : triangle.vertices)
                {
                    if (index == gone)
                        index = keeper;
                }

                const bool degenerate =
                    triangle.vertices[0] == triangle.vertices[1]
                    || triangle.vertices[1] == triangle.vertices[2]
                    || triangle.vertices[0] == triangle.vertices[2];

                if (!degenerate)
                {
                    vertexTriangles[keeper].push_back(triangleIndex);
                    continue;
                }

                triangle.alive = false;
                ++removedTriangles;

                for (VertexIndex index : triangle.vertices)
                {
                    auto& list = vertexTriangles[index];
                    const auto it = std::find(
                        list.begin(),
                        list.end(),
                        triangleIndex
                    );

                    if (it != list.end())
                        list.erase(it);
                }
            }

            std::vector<VertexIndex> neighbors;

            for (std::uint32_t triangleIndex : vertexTriangles[keeper])
            {
                const Triangle& triangle = triangles[triangleIndex];

                if (!triangle.alive)
                    continue;

                for (VertexIndex index : triangle.vertices)
                {
                    if (index != keeper)
                        neighbors.push_back(index);
                }
            }

            std::sort(neighbors.begin(), neighbors.end());
            neighbors.erase(
                std::unique(neighbors.begin(), neighbors.end()),
                neighbors.end()
            );

            for (VertexIndex neighbor : neighbors)
            {
                queue.push(makeEdge(
                    keeper,
                    neighbor,
                    quadrics,
                    positions,
                    versions,
                    sequence++
                ));
            }

            return removedTriangles;
        };

        while (liveTriangles > targetTriangles && !queue.empty())
        {
            const Edge edge = queue.top();
            queue.pop();

            if (removed[edge.a] || removed[edge.b])
                continue;

            if (edge.versionA != versions[edge.a]
                || edge.versionB != versions[edge.b])
            {
                continue;
            }

            liveTriangles -= collapse(
                edge.a,
                edge.b,
                edge.target
            );
        }

        std::vector<bool> referenced(totalVertices, false);

        for (const Triangle& triangle : triangles)
        {
            if (!triangle.alive)
                continue;

            for (VertexIndex index : triangle.vertices)
                referenced[index] = true;
        }

        const VertexIndex invalid =
            std::numeric_limits<VertexIndex>::max();

        std::vector<VertexIndex> remap(
            totalVertices,
            invalid
        );

        std::size_t outputVertexCount = 0;

        for (std::size_t i = 0; i < totalVertices; ++i)
        {
            if (referenced[i])
                remap[i] = static_cast<VertexIndex>(outputVertexCount++);
        }

        std::vector<std::byte> outputVertices;
        outputVertices.reserve(outputVertexCount * stride);

        for (std::size_t i = 0; i < totalVertices; ++i)
        {
            if (!referenced[i])
                continue;

            const std::byte* source =
                workVertices.data() + i * stride;

            outputVertices.insert(
                outputVertices.end(),
                source,
                source + stride
            );
        }

        std::vector<VertexIndex> outputIndices;
        outputIndices.reserve(liveTriangles * 3);

        for (const Triangle& triangle : triangles)
        {
            if (!triangle.alive)
                continue;

            outputIndices.push_back(remap[triangle.vertices[0]]);
            outputIndices.push_back(remap[triangle.vertices[1]]);
            outputIndices.push_back(remap[triangle.vertices[2]]);
        }

        if (outputIndices.empty())
            return false;

        m_vertices = std::move(outputVertices);
        m_indices = std::move(outputIndices);

        clearLods();
        invalidateGpu();

        return true;
    }

    bool Mesh::upload(LavaVK::Device& device)
    {
        if (m_vertices.empty())
            return false;

        LavaVK::BufferCreateInfo vertexInfo{};
        vertexInfo.size = m_vertices.size();
        vertexInfo.usage = LavaVK::BufferUsage::Vertex;
        vertexInfo.memory = LavaVK::MemoryUsage::CPU_TO_GPU;

        std::optional<LavaVK::Buffer> vertexBuffer;
        vertexBuffer.emplace(device, vertexInfo);
        vertexBuffer->upload(m_vertices.data(), m_vertices.size());

        std::optional<LavaVK::Buffer> indexBuffer;

        if (!m_indices.empty())
        {
            LavaVK::BufferCreateInfo indexInfo{};
            indexInfo.size = m_indices.size() * sizeof(VertexIndex);
            indexInfo.usage = LavaVK::BufferUsage::Index;
            indexInfo.memory = LavaVK::MemoryUsage::CPU_TO_GPU;

            indexBuffer.emplace(device, indexInfo);
            indexBuffer->upload(m_indices.data(), indexInfo.size);
        }

        m_vertexBuffer = std::move(vertexBuffer);
        m_indexBuffer = std::move(indexBuffer);

        return true;
    }

    void Mesh::releaseGpu()
    {
        m_indexBuffer.reset();
        m_vertexBuffer.reset();
    }
}
