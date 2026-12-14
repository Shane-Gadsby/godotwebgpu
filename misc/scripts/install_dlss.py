#!/usr/bin/env python3
"""Fetch NVIDIA's NGX / DLSS SDK for `scons dlss=yes` (Linux x86_64).

The SDK is NVIDIA's, under the NVIDIA RTX SDKs licence (LICENSE.txt in NVIDIA's DLSS repository). That licence does
not let this repository carry its headers or libraries, nor a build with them be handed on under the fork's own
terms, so nothing of it is committed: each person who builds with DLSS downloads it here, from NVIDIA's own
repository, and accepts the licence by passing --accept-nvidia-license (or setting DLSS_ACCEPT_NVIDIA_LICENSE=1).
Every file is checked against the SHA-256 pinned below. See webgpu_notes/TASKS.md 2.70 for the licence reading.

Usage: python misc/scripts/install_dlss.py --accept-nvidia-license [--force] [--with-rr] [--with-fg]
  --with-rr / --with-fg also fetch the Ray Reconstruction / Frame Generation runtime libraries (Viewport.dlss_ray_reconstruction
  and Viewport.dlss_frame_generation need them).
"""

if __name__ != "__main__":
    raise SystemExit(f'Utility script "{__file__}" should not be used as a module!')

import hashlib
import os
import sys
import urllib.parse
import urllib.request

# Base Godot dependencies path (the same place install_accesskit.py uses).
deps_folder = os.getenv("LOCALAPPDATA")
if deps_folder and not os.getenv("MSYSTEM"):
    deps_folder = os.path.join(deps_folder, "Godot", "build_deps")
else:
    deps_folder = os.path.join("bin", "build_deps")

DLSS_TAG = "v310.9.16"
LICENSE_URL = "https://raw.githubusercontent.com/NVIDIA/DLSS/" + DLSS_TAG + "/"
LICENSE_SHA256 = "d4216e39ebef5f9b50a6712ebb37beeb5379862a67733a9999c651f21592aaf0"

# Repository path -> SHA-256.
FILES = {
    "include/nvsdk_ngx_defs_dlssd.h": "2e97fe1595b1334f71b51724f2cb67496e8c296a7a2eec5606da53055882e716",
    "include/nvsdk_ngx_defs_dlssg.h": "c29765ab9e0125f9d724ae9811cc2abe03738d17486ec8eee80d78a1504549e1",
    "include/nvsdk_ngx_defs.h": "ea23f33497cd274860d1c25a97644fce807dcb0037c594547203343103fad03e",
    "include/nvsdk_ngx_defs_vk.h": "0a24d0861ace7d6b9362a67b7f08bea1b33ea123c5ce730b19133de8a891d031",
    "include/nvsdk_ngx.h": "dc38e7467cf415379c9d12ae1b6e4a494c453ed92720fb53e92aecb523e7b848",
    "include/nvsdk_ngx_helpers_cuda.h": "f2851a76107bdf4fbcb7b261f3c35573c312d8ecb4bc18fb02d9e2cec7705042",
    "include/nvsdk_ngx_helpers_d3d.h": "ec75224f36ed6580baaf250fa83620405ad81a1d98c2c436654a0c9cf6a6b8ba",
    "include/nvsdk_ngx_helpers_dlssd_cuda.h": "7e35cde214d905346a487b9a28c05d35e1c55b480e237fe3de69580a7e332730",
    "include/nvsdk_ngx_helpers_dlssd_d3d.h": "6df9d02c6f47feee3afc8d12340a9f554a7ddce4ddacb1b6a13a42b26c2c6293",
    "include/nvsdk_ngx_helpers_dlssd.h": "a25fdda925b479dfe869593aeba311ef08793da54e0391f2fe2fe756cbef5532",
    "include/nvsdk_ngx_helpers_dlssd_vk.h": "11df8fbda532a97fe867c8ef2b40058b49b7898183710f3468e55b1eedb8f40b",
    "include/nvsdk_ngx_helpers_dlssg_d3d.h": "6335ebcb95de39a361e87fe0257d6ce0723e5d8deaa15db3b35afacf2b3f4220",
    "include/nvsdk_ngx_helpers_dlssg.h": "6881d21419c40c78ec948b326902ece09fc112b0223144d51c4905f3fced7a1f",
    "include/nvsdk_ngx_helpers_dlssg_vk.h": "b371d90b9f4372b9a415e68a0afbdc2f31b7b552e219a9637d848749bc965316",
    "include/nvsdk_ngx_helpers.h": "5bcbadfe7478b802cf6d3aca4dc5ddd7d0889b99726e69c63f9e9bd555f44471",
    "include/nvsdk_ngx_helpers_vk.h": "c192bff72138f12f770db48e12c1d8f712dfc81ea0e8e055ebb27d8dd1b31623",
    "include/nvsdk_ngx_loader.h": "abdf5f66a692620538357d29fdf78e3e2a677ee8140b7a638962ecb766585e75",
    "include/nvsdk_ngx_params_dlssd.h": "d41e3ba8f1d72583b55273092c99bf426dc4a0d46de827229e25d5b1325a370e",
    "include/nvsdk_ngx_params_dlssg.h": "c24fa5aa68ffa2808c828b75cfa32843f1606f80a145f84055ac450d7e6c74ad",
    "include/nvsdk_ngx_params.h": "943bc8cc5cdae03b6303016fbad3183636f2335ae27a2d18776798c3b4efabbc",
    "include/nvsdk_ngx_standalone_common.h": "38413c3338b0aea0202c07da95d426bfee7080a42913823fa2d9dd585b087b53",
    "include/nvsdk_ngx_standalone_cuda.h": "b23436ed5040051ac8e81554c9af080f2463c941435bbc3b82222e5431a09499",
    "include/nvsdk_ngx_vk.h": "2d364ce7132881eb669e9498fd570d74cba563b1fbebc82c235f8e1ad2dd8b6d",
    "lib/Linux_x86_64/libnvsdk_ngx.a": "d3c50bb0d9624fc35e502a8e929b8fc1e2b505017ebdb84c0d5b627e11a235df",
    "lib/Linux_x86_64/dev/libnvidia-ngx-dlss.so.310.9.16": "0d818e0ed6deb845e8012e1fd6ccaf65f8c928d4f804d7842c2d7fce89c9df71",
    "lib/Linux_x86_64/rel/libnvidia-ngx-dlss.so.310.9.16": "30982c937afed85c96b8d313323de9a650a2eec6de1bb0f714b21750f4ce98f6",
    "lib/Linux_x86_64/dev/libnvidia-ngx-dlssd.so.310.9.16": "a4c2d2cec10fdd7b26817ba0efd1a5b8bd17204bf62ce26376172c52f5a923ba",
    "lib/Linux_x86_64/rel/libnvidia-ngx-dlssd.so.310.9.16": "a5d59de18841f15779039dda567a15dd723ba737915f489271fdb5f109fbfb96",
    "lib/Linux_x86_64/dev/libnvidia-ngx-dlssg.so.310.9.16": "87dc6779cf2cd808562eb3456f0f8c2bb4300ad8733b629be2c2c416b957f4e3",
    "lib/Linux_x86_64/rel/libnvidia-ngx-dlssg.so.310.9.16": "574839cae01c835de4d5845c36ca9cf75361f8160bd52397142c36a24e29e6f7",
}

args = sys.argv[1:]

# What the engine needs: the Vulkan headers, the loader library and the Super Resolution model.
WANTED = [
    "include/",
    "lib/Linux_x86_64/libnvsdk_ngx.a",
    "lib/Linux_x86_64/rel/libnvidia-ngx-dlss.so.",
    "lib/Linux_x86_64/dev/libnvidia-ngx-dlss.so.",
]
if "--with-rr" in args:
    WANTED += ["lib/Linux_x86_64/rel/libnvidia-ngx-dlssd.so.", "lib/Linux_x86_64/dev/libnvidia-ngx-dlssd.so."]
if "--with-fg" in args:
    WANTED += ["lib/Linux_x86_64/rel/libnvidia-ngx-dlssg.so.", "lib/Linux_x86_64/dev/libnvidia-ngx-dlssg.so."]

dlss_folder = os.path.join(deps_folder, "dlss")
version_file = os.path.join(dlss_folder, "version")
want_version = DLSS_TAG + (" rr" if "--with-rr" in args else "") + (" fg" if "--with-fg" in args else "")

if "--force" not in args and os.path.isfile(version_file):
    with open(version_file) as f:
        if f.read().strip() == want_version:
            print(f"NVIDIA DLSS SDK {want_version} is already installed in {dlss_folder} (--force to reinstall).\n")
            sys.exit(0)

if "--accept-nvidia-license" not in args and os.getenv("DLSS_ACCEPT_NVIDIA_LICENSE") != "1":
    print(
        "The NVIDIA DLSS SDK is licensed by NVIDIA, not by this project (LICENSE.txt in NVIDIA's DLSS repository):\n"
        "it limits redistribution, requires telling NVIDIA before a commercial release, and allows the libraries only\n"
        "inside an application that does more than the SDK does. Read it, then run this again with\n"
        "--accept-nvidia-license to download the SDK from NVIDIA's repository into " + dlss_folder + "."
    )
    sys.exit(1)


def fetch(path: str, expected: str) -> bytes:
    url = LICENSE_URL + urllib.parse.quote(path)
    print(f"Downloading {path} ...")
    with urllib.request.urlopen(url) as response:
        data: bytes = response.read()
    got = hashlib.sha256(data).hexdigest()
    if got != expected:
        raise SystemExit(f"{path}: SHA-256 is {got}, expected {expected}. Refusing to install.")
    return data


def write(rel_path: str, data: bytes) -> None:
    target = os.path.join(dlss_folder, rel_path)
    os.makedirs(os.path.dirname(target), exist_ok=True)
    with open(target, "wb") as f:
        f.write(data)


if os.path.isfile(version_file):
    os.remove(version_file)  # Written last, so it only exists once an install completed.
os.makedirs(dlss_folder, exist_ok=True)

write("LICENSE.txt", fetch("LICENSE.txt", LICENSE_SHA256))
for path, digest in FILES.items():
    if not any(path.startswith(w) for w in WANTED):
        continue
    if path.endswith("libnvsdk_ngx.a"):
        write("lib/libnvsdk_ngx.a", fetch(path, digest))
    elif path.startswith("lib/"):
        # lib/Linux_x86_64/<rel|dev>/libnvidia-ngx-*.so.<version> -> lib/<rel|dev>/...
        write(path.replace("lib/Linux_x86_64/", "lib/", 1), fetch(path, digest))
    else:
        write(path, fetch(path, digest))

with open(version_file, "w") as f:
    f.write(want_version)

print(f"NVIDIA DLSS SDK {want_version} installed in {dlss_folder}.\n")
