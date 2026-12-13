#pragma once
#include "LavaEngine/Container.hpp"
#include "../external/glm/glm/ext/matrix_clip_space.hpp"
#include "../external/glm/glm/ext/matrix_transform.hpp"
#include "../external/glm/glm/gtc/constants.hpp"
#define GLM_ENABLE_EXPERIMENTAL
#include <../external/glm/glm/gtc/quaternion.hpp>
#include <../external/glm/glm/gtx/quaternion.hpp>

#include "LavaEngine/InputHandler.hpp"

namespace LavaEngine
{
    class InputHandler;

    class Camera: LavaEngine::Container
    {
        public:
        Camera(glm::vec3 position= {0, 0, 0}, glm::vec3 rotation = {0, 0, 0},
            float fov = 45.0f, float aspect = 1.0f, float near = 0.01f, float far = 1000.0f):
        m_position{position}, m_rotation{rotation},
        m_fov{fov}, m_aspect{aspect}, m_near{near}, m_far{far} {}

        ~Camera() override = default;

        void updateVectors()
        {

            // Construct orientation from pitch, yaw and roll
            const glm::quat orientation = glm::quat(glm::radians(m_rotation));

            // Rotate the default camera vectors
            m_front = glm::normalize(orientation * glm::vec3(0.0f, 0.0f, -1.0f));
            m_up    = glm::normalize(orientation * glm::vec3(0.0f, 1.0f, 0.0f));
            m_right = glm::normalize(glm::cross(m_front, m_up));
        }

        [[nodiscard]] glm::mat4 viewMatrix() const
        {
            return glm::lookAt(m_position, m_position + m_front, m_up);
        }

        [[nodiscard]] glm::mat4 projectionMatrix() const
        {
            auto proj =  glm::perspective(m_fov, m_aspect, m_near, m_far);
            proj[1][1] *= -1.0f;

            return proj;
        }

        [[nodiscard]] glm::mat4 viewProjectionMatrix() const
        {
            return projectionMatrix() * viewMatrix();
        }

        [[nodiscard]] const glm::vec3& position() const
        {
            return m_position;
        }

        void setPosition(const glm::vec3& position)
        {
            m_position = position;
        }

        void setRotation(const glm::vec3& rotation)
        {
            m_rotation = rotation;
        }

        void cameraController(const LavaEngine::InputHandler& input, float dt)
        {
            const bool looking =
                input.isMouseButtonDown(GLFW_MOUSE_BUTTON_RIGHT);

            if (looking)
            {
                input.setCursorMode(GLFW_CURSOR_DISABLED);

                const glm::vec2 delta = input.mouseDelta();
                const float sensitivity = 0.1f;

                m_rotation.y -= delta.x * sensitivity;

                // Subtracted: screen Y grows downward, so a negative
                // delta.y (mouse moved up) should increase pitch.
                m_rotation.x = std::clamp(
                    m_rotation.x - delta.y * sensitivity,
                    -89.0f,
                    89.0f
                );

                updateVectors();
            }
            else
            {
                input.setCursorMode(GLFW_CURSOR_NORMAL);
            }

            const float distance = m_moveSpeed * dt;

            if (input.isKeyDown(GLFW_KEY_W))
                m_position += m_front * distance;
            if (input.isKeyDown(GLFW_KEY_S))
                m_position -= m_front * distance;
            if (input.isKeyDown(GLFW_KEY_A))
                m_position -= m_right * distance;
            if (input.isKeyDown(GLFW_KEY_D))
                m_position += m_right * distance;
            if (input.isKeyDown(GLFW_KEY_SPACE))
                m_position += m_worldUp * distance;
            if (input.isKeyDown(GLFW_KEY_LEFT_CONTROL))
                m_position -= m_worldUp * distance;
        }

        float moveSpeed() const { return m_moveSpeed; }
        void setMoveSpeed(float speed) { m_moveSpeed = speed; }

        void setFOV(float fov) { m_fov = fov; }
        void setAspectRatio(float aspect) { m_aspect = aspect; }

        private:
        glm::vec3 m_position{0.0f, 0.0f, 3.0f};
        glm::vec3 m_front{0.0f, 0.0f, -1.0f};
        glm::vec3 m_up{0.0f, 1.0f, 0.0f};
        glm::vec3 m_right{1.0f, 0.0f, 0.0f};
        glm::vec3 m_worldUp{0.0f, 1.0f, 0.0f};

        // Yaw starts at -90 degrees so the camera faces -Z initially,
        // matching the old hardcoded glm::lookAt's view direction.
        glm::vec3 m_rotation{0.0f, 0.0f, 0.0f};

        float m_fov = 90.0f;
        float m_aspect = 1.0f;
        float m_near = 0.01f;
        float m_far = 1000.0f;

        float m_moveSpeed = 3.0f;
    };
}
