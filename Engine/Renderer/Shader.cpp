#include "Shader.h"
#include <fstream>
#include <sstream>
#include <iostream>

unsigned int Shader::CompileStage(GLenum type, const char* source, const std::string& label)
{
    unsigned int shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);

    int success = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (!success)
    {
        char infoLog[1024];
        glGetShaderInfoLog(shader, sizeof(infoLog), nullptr, infoLog);
        std::cerr << "[Shader] Compile error (" << label << "):\n" << infoLog << "\n";
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

Shader Shader::FromSource(const char* vertexSource, const char* fragmentSource, const char* debugName)
{
    Shader s;
    unsigned int vs = CompileStage(GL_VERTEX_SHADER, vertexSource, std::string(debugName) + ":VS");
    unsigned int fs = CompileStage(GL_FRAGMENT_SHADER, fragmentSource, std::string(debugName) + ":FS");
    if (!vs || !fs)
    {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return s;
    }

    s.ID = glCreateProgram();
    glAttachShader(s.ID, vs);
    glAttachShader(s.ID, fs);
    glLinkProgram(s.ID);

    int success = 0;
    glGetProgramiv(s.ID, GL_LINK_STATUS, &success);
    if (!success)
    {
        char infoLog[1024];
        glGetProgramInfoLog(s.ID, sizeof(infoLog), nullptr, infoLog);
        std::cerr << "[Shader] Link error (" << debugName << "):\n" << infoLog << "\n";
        glDeleteProgram(s.ID);
        s.ID = 0;
    }

    glDeleteShader(vs);
    glDeleteShader(fs);
    return s;
}

Shader::Shader(const char* vertexPath, const char* fragmentPath)
{
    std::ifstream vertexFile(vertexPath);
    std::ifstream fragmentFile(fragmentPath);

    if (!vertexFile.is_open())
    {
        std::cerr << "[Shader] Failed to open vertex shader: " << vertexPath << "\n";
        return;
    }
    if (!fragmentFile.is_open())
    {
        std::cerr << "[Shader] Failed to open fragment shader: " << fragmentPath << "\n";
        return;
    }

    std::stringstream vStream, fStream;
    vStream << vertexFile.rdbuf();
    fStream << fragmentFile.rdbuf();
    std::string vCode = vStream.str();
    std::string fCode = fStream.str();

    Shader compiled = FromSource(vCode.c_str(), fCode.c_str(), vertexPath);
    ID = compiled.ID;
    compiled.ID = 0;
}

Shader::~Shader()
{
    Destroy();
}

Shader::Shader(Shader&& other) noexcept : ID(other.ID)
{
    other.ID = 0;
}

Shader& Shader::operator=(Shader&& other) noexcept
{
    if (this != &other)
    {
        Destroy();
        ID = other.ID;
        other.ID = 0;
    }
    return *this;
}

void Shader::Destroy()
{
    if (ID)
    {
        glDeleteProgram(ID);
        ID = 0;
    }
}

void Shader::use() const
{
    glUseProgram(ID);
}

void Shader::SetBool(const std::string& name, bool value) const
{
    glUniform1i(glGetUniformLocation(ID, name.c_str()), static_cast<int>(value));
}

void Shader::SetInt(const std::string& name, int value) const
{
    glUniform1i(glGetUniformLocation(ID, name.c_str()), value);
}

void Shader::SetFloat(const std::string& name, float value) const
{
    glUniform1f(glGetUniformLocation(ID, name.c_str()), value);
}

void Shader::SetVector3(const std::string& name, float x, float y, float z) const
{
    glUniform3f(glGetUniformLocation(ID, name.c_str()), x, y, z);
}

void Shader::SetVector3(const std::string& name, const glm::vec3& v) const
{
    glUniform3f(glGetUniformLocation(ID, name.c_str()), v.x, v.y, v.z);
}

void Shader::SetVector4(const std::string& name, const glm::vec4& v) const
{
    glUniform4f(glGetUniformLocation(ID, name.c_str()), v.x, v.y, v.z, v.w);
}

void Shader::SetMatrix(const std::string& name, const glm::mat4& matrix) const
{
    glUniformMatrix4fv(glGetUniformLocation(ID, name.c_str()), 1, GL_FALSE, &matrix[0][0]);
}
