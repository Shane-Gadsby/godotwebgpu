#!/usr/bin/env bash
# C# probe (task 642): the HtmlView API from C# on a mono editor: a model class, on: handlers on C# methods, bind:for over a
# Godot.Collections.Array, a C# HtmlView subclass and signal, a C# component, HtmlUITester. Builds the assemblies the mono editor
# needs (once, into bin/GodotSharp) unless they are there, builds the project against a local NuGet feed and runs it headless.
# Usage: modules/html_ui/tests/csharp/run.sh [mono editor binary]   (needs the dotnet SDK, and a mono editor built with
# module_mono_enabled=yes; the C# glue is generated and built on first use)
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../../../.." && pwd)"
editor="$(realpath "${1:-$root/bin/godot.linuxbsd.editor.x86_64.mono}")"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
export NUGET_PACKAGES="$work/nuget-packages" DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1 DOTNET_SKIP_FIRST_TIME_EXPERIENCE=1

if [ ! -d "$root/bin/GodotSharp/Api" ]; then
	"$editor" --headless --generate-mono-glue "$root/modules/mono/glue" >/dev/null
	python3 "$root/modules/mono/build_scripts/build_assemblies.py" --godot-output-dir="$root/bin" --godot-platform=linuxbsd >"$work/assemblies.log" 2>&1 || { tail -30 "$work/assemblies.log"; exit 1; }
fi

# A local NuGet feed holding the SDK and GodotSharp this tree built: nothing is fetched and nothing goes to ~/.nuget.
feed="$work/feed"
mkdir -p "$feed"
cp "$root"/modules/mono/editor/Godot.NET.Sdk/Godot.NET.Sdk/bin/Release/Godot.NET.Sdk.*.nupkg \
	"$root"/modules/mono/editor/Godot.NET.Sdk/Godot.SourceGenerators/bin/Release/Godot.SourceGenerators.*.nupkg \
	"$root"/modules/mono/glue/GodotSharp/GodotSharp/bin/Release/GodotSharp.*.nupkg \
	"$root"/modules/mono/glue/GodotSharp/GodotSharpEditor/bin/Release/GodotSharpEditor.*.nupkg "$feed/"
project="$work/project"
cp -r "$here/project" "$project"
cat >"$project/nuget.config" <<NUGET
<?xml version="1.0" encoding="utf-8"?>
<configuration>
  <packageSources>
    <clear />
    <add key="local" value="$feed" />
  </packageSources>
</configuration>
NUGET

(cd "$project" && dotnet build -c Debug >"$work/build.log" 2>&1) || { tail -40 "$work/build.log"; echo "FAIL: dotnet build"; exit 1; }

code=0
timeout 180 "$editor" --headless --no-header --path "$project" --quit-after 600 >"$work/log" 2>&1 || code=$?
grep "CHECK\|HTML_UI_CSHARP" "$work/log" || true
if [ "$code" -ne 0 ] || ! grep -q "HTML_UI_CSHARP_FAILURES=0" "$work/log"; then
	echo "FAIL csharp probe (exit $code)"
	head -80 "$work/log" | sed 's/^/    /'
	exit 1
fi
echo "ok   csharp probe"
