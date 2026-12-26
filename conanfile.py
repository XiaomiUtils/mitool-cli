import os

from conan import ConanFile
from conan.tools.cmake import CMakeDeps, CMakeToolchain
from conan.tools.files import copy


class MitoolCliConan(ConanFile):
    settings = "os", "compiler", "build_type", "arch"

    def requirements(self):
        self.requires("libiconv/1.18", override=True)
        self.requires("openssl/3.6.2")
        self.requires("nlohmann_json/3.12.0")
        self.requires("libarchive/3.8.7")
        self.requires("cli11/2.7.2")
        self.requires("libcurl/8.20.0")
        self.requires("libuv/1.53.0")

    def generate(self):
        CMakeDeps(self).generate()
        CMakeToolchain(self, generator="Ninja").generate()
        for dep in self.dependencies.host.values():
            if dep.package_folder:
                copy(
                    self,
                    "*",
                    src=os.path.join(dep.package_folder, "licenses"),
                    dst=os.path.join(
                        self.generators_folder, "licenses", str(dep.ref.name)
                    ),
                )
