# Install script for directory: D:/Users/David/Documents/Visual Studio 2010/Projects/sparkengine/spark2/projects/engine

# Set the install prefix
IF(NOT DEFINED CMAKE_INSTALL_PREFIX)
  SET(CMAKE_INSTALL_PREFIX "C:/Program Files/SPARK")
ENDIF(NOT DEFINED CMAKE_INSTALL_PREFIX)
STRING(REGEX REPLACE "/$" "" CMAKE_INSTALL_PREFIX "${CMAKE_INSTALL_PREFIX}")

# Set the install configuration name.
IF(NOT DEFINED CMAKE_INSTALL_CONFIG_NAME)
  IF(BUILD_TYPE)
    STRING(REGEX REPLACE "^[^A-Za-z0-9_]+" ""
           CMAKE_INSTALL_CONFIG_NAME "${BUILD_TYPE}")
  ELSE(BUILD_TYPE)
    SET(CMAKE_INSTALL_CONFIG_NAME "Release")
  ENDIF(BUILD_TYPE)
  MESSAGE(STATUS "Install configuration: \"${CMAKE_INSTALL_CONFIG_NAME}\"")
ENDIF(NOT DEFINED CMAKE_INSTALL_CONFIG_NAME)

# Set the component getting installed.
IF(NOT CMAKE_INSTALL_COMPONENT)
  IF(COMPONENT)
    MESSAGE(STATUS "Install component: \"${COMPONENT}\"")
    SET(CMAKE_INSTALL_COMPONENT "${COMPONENT}")
  ELSE(COMPONENT)
    SET(CMAKE_INSTALL_COMPONENT)
  ENDIF(COMPONENT)
ENDIF(NOT CMAKE_INSTALL_COMPONENT)

IF(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for each subdirectory.
  INCLUDE("D:/Users/David/Documents/Visual Studio 2010/Projects/sparkengine/spark2/projects/buildx64/engine/core/cmake_install.cmake")
  INCLUDE("D:/Users/David/Documents/Visual Studio 2010/Projects/sparkengine/spark2/projects/buildx64/engine/irr/cmake_install.cmake")
  INCLUDE("D:/Users/David/Documents/Visual Studio 2010/Projects/sparkengine/spark2/projects/buildx64/engine/ogl/cmake_install.cmake")
  INCLUDE("D:/Users/David/Documents/Visual Studio 2010/Projects/sparkengine/spark2/projects/buildx64/engine/dx9/cmake_install.cmake")
  INCLUDE("D:/Users/David/Documents/Visual Studio 2010/Projects/sparkengine/spark2/projects/buildx64/engine/external/cmake_install.cmake")

ENDIF(NOT CMAKE_INSTALL_LOCAL_ONLY)

IF(CMAKE_INSTALL_COMPONENT)
  SET(CMAKE_INSTALL_MANIFEST "install_manifest_${CMAKE_INSTALL_COMPONENT}.txt")
ELSE(CMAKE_INSTALL_COMPONENT)
  SET(CMAKE_INSTALL_MANIFEST "install_manifest.txt")
ENDIF(CMAKE_INSTALL_COMPONENT)

FILE(WRITE "D:/Users/David/Documents/Visual Studio 2010/Projects/sparkengine/spark2/projects/buildx64/engine/${CMAKE_INSTALL_MANIFEST}" "")
FOREACH(file ${CMAKE_INSTALL_MANIFEST_FILES})
  FILE(APPEND "D:/Users/David/Documents/Visual Studio 2010/Projects/sparkengine/spark2/projects/buildx64/engine/${CMAKE_INSTALL_MANIFEST}" "${file}\n")
ENDFOREACH(file)
