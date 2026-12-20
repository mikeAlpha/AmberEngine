#pragma once
#include <string>
#include <glad/glad.h>
#include <glm/glm.hpp>

class Shader {
public:
    unsigned int ID = 0;

    Shader() = default;
    Shader(const char* vertexPath, const char* fragmentPath);
    static Shader FromSource(const char* vertexSource, const char* fragmentSource, const char* debugName = "inline");
    ~Shader();

    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;
    Shader(Shader&& other) noexcept;
    Shader& operator=(Shader&& other) noexcept;

    bool IsValid() const { return ID != 0; }
    void use() const;
    void SetBool(const std::string& name, bool value) const;
    void SetInt(const std::string& name, int value) const;
    void SetFloat(const std::string& name, float value) const;
    void SetVector3(const std::string& name, float x, float y, float z) const;
    void SetVector3(const std::string& name, const glm::vec3& v) const;
    void SetVector4(const std::string& name, const glm::vec4& v) const;
    void SetMatrix(const std::string& name, const glm::mat4& matrix) const;
    void Destroy();

private:
    static unsigned int CompileStage(GLenum type, const char* source, const std::string& label);
};
