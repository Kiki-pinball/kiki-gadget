#pragma once

#include <cstdint>

namespace kiki::native::rom_set {
// ARM guest libraries omitted by VPMU. The SPIKE 2 game and Kiki's video
// interposer need these libraries and their dependencies. Fingerprints
// match the common Stern system in eight independently checked card sets.
// Only copy these specific files from a verified source, never its game or state.
struct GuestLibrary {
    const char *name;       // guest soname or plugin under /usr/lib
    const char *file;       // target of the card's symlink
    std::uint32_t bytes;
    const char *sha256;
};
inline constexpr GuestLibrary vpmuLibraries[] = {
    {"libEGL.so.1", "libEGL.so.1.0", 552990,
     "24a00258b4b60007b812c38c6f1e8b6e67e1c2c6fc1d2f6b688347deb8a532be"},
    {"libGAL.so", "libGAL.so", 4672004,
     "42a0461e0003fab95d402ccce5eeccd76c1d81dee3db70f0e02c73f797a08a23"},
    {"libGAL_egl.so", "libGAL_egl.so", 86175,
     "7ef2d613eb61c3c6ca0be0fbd69fdc60092998b61b291975451f94ce713411ae"},
    {"libGLESv2.so.2", "libGLESv2.so.2.0.0", 4427382,
     "15e28806e73a61fcc31e648e1698f75358b1a522fb475bd9c25ab3fa372e41d5"},
    {"libVSC.so", "libVSC.so", 2041437,
     "dc3cc9d096b0bf7c76e4d8b85681ad4ba122bdbb7dc0fc14bb1d13271054fe68"},
    {"libasound.so.2", "libasound.so.2.0.0", 807400,
     "b9692724caf9494f9dd20e37fba28b39d5e650f8aefff72a4feed1fa16a4a102"},
    {"libgobject-2.0.so.0", "libgobject-2.0.so.0.4200.1", 305692,
     "3fc40a58b3d1148a99b5cfac7ed387206362de756fbf93749c1ca3057b5493c0"},
    {"libglib-2.0.so.0", "libglib-2.0.so.0.4200.1", 1138472,
     "e01e3a2dd07500823addab8860a68c71488cee180e0da47a07fbb9c65e59a3a1"},
    {"libffi.so.6", "libffi.so.6.0.4", 26612,
     "15b2214901aa29f267c7a1fbbc8d7bec957e786e15dc4eca30f6cf37c3ccceab"},
    {"libgstreamer-0.10.so.0", "libgstreamer-0.10.so.0.30.0", 869380,
     "754ddfb3331a3e592e90f1ae65fb37222e416c97289068841baad7f56c88b492"},
    {"libgthread-2.0.so.0", "libgthread-2.0.so.0.4200.1", 3860,
     "75877c8ae8e15e6890644a6d39c1c0b1fe0b7eaffde4e08352424df74ca27372"},
    {"libgmodule-2.0.so.0", "libgmodule-2.0.so.0.4200.1", 9972,
     "e649b7ac3a48123bd3f2f84e89b3cef98e959037a5da196a792d39d70f65a114"},
    {"libxml2.so.2", "libxml2.so.2.9.2", 1176464,
     "c17cbbdbc4829e2217b8cdbb60a9ac8de5fb6b8f4594513eff27516585d74fd2"},
    {"libgstapp-0.10.so.0", "libgstapp-0.10.so.0.25.0", 43448,
     "b66e6574d5e14c244378cc196fd80da1869ce9c4180523c869af61bc583bf851"},
    {"libgstbase-0.10.so.0", "libgstbase-0.10.so.0.30.0", 341012,
     "4e2f4237ef7e48798dfbc09b9d0ad269c1bae2d4cd7090758fb6e726204dda03"},
    {"libgstvideo-0.10.so.0", "libgstvideo-0.10.so.0.25.0", 74756,
     "5abe05736bbe64ffdd92bc6f4f2595b9e0269bdd62e4866b423411f57ae2e25e"},
    {"gstreamer-0.10/libgstcoreelements.so", "gstreamer-0.10/libgstcoreelements.so", 266172,
     "bcb958fe10ce5665dd4ec25c082dd0150e9cfa28ba12b9bb2bf53c666d122b3b"},
    {"gstreamer-0.10/libgstisomp4.so", "gstreamer-0.10/libgstisomp4.so", 344368,
     "b245c8a3126cb99d8121d54fb77dad4d4f1b4198ad08588dbaefa0fb322c880c"},
    {"libgstriff-0.10.so.0", "libgstriff-0.10.so.0.25.0", 52296,
     "5193b9786a383a618bb241ccfcf33e383f266ec2ee248d2f37a81c10f7580a65"},
    {"libgstaudio-0.10.so.0", "libgstaudio-0.10.so.0.25.0", 219332,
     "0a826e875ab41eec46d4ce5636b4cefaf55a227ee744d5cec092891d30fed5c3"},
    {"libgstpbutils-0.10.so.0", "libgstpbutils-0.10.so.0.25.0", 126696,
     "58732c05a0ab769ff009d84d3e24bb33f4f09ddca90f92dc64b44187ea83a88a"},
    {"libgstinterfaces-0.10.so.0", "libgstinterfaces-0.10.so.0.25.0", 56700,
     "87afc4f69834b40de175802f4625fa93665e24d2f173dd0be12750c635f8b6d6"},
    {"libgsttag-0.10.so.0", "libgsttag-0.10.so.0.25.0", 203944,
     "13028f9613ed78dda5dde3868f7fe39a9bac33790e2bb607335e0bc4fb1598fd"},
    {"libgstrtp-0.10.so.0", "libgstrtp-0.10.so.0.25.0", 82740,
     "9e10060f62807dd1df3453ec5f891f5bc14a5dbe6de1847afd3a13570e02339a"},
    {"gstreamer-0.10/libgstapp.so", "gstreamer-0.10/libgstapp.so", 3672,
     "7d1fec8dff1580f5faf7ab9d046ebb89898fdcc352ae7f846e8e96a529a8a92e"},
};
} // namespace kiki::native::rom_set
