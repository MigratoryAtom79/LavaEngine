
#pragma once

#include "Project.hpp"

class BuildSystem
{
public:
    explicit BuildSystem(const Project& project);

    void configure();
    void build();
    void compile();
    void buildExecutable();

private:
    bool runProcess(const std::vector<std::string>& arguments) const;

    const Project& m_project;
};
