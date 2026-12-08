#!/usr/bin/env python3
"""Writes the Projucer project used to build OHMPACKS for Android.

JUCE's CMake API does not build Android apps, so CI generates an Android Studio
(Gradle) project with the Projucer instead. The source list is read from the
repository each time, so it never drifts from app/CMakeLists.txt.

    python3 mobile/android/make_jucer.py --juce path/to/JUCE --out build-android
    Projucer --resave build-android/OHMPACKS.jucer
    cd build-android/Builds/Android && gradle assembleRelease
"""
import argparse
import pathlib
import re
from xml.sax.saxutils import quoteattr

ROOT = pathlib.Path(__file__).resolve().parents[2]

MODULES = [
    "juce_core", "juce_events", "juce_data_structures", "juce_graphics",
    "juce_gui_basics", "juce_gui_extra", "juce_audio_basics", "juce_audio_devices",
    "juce_audio_formats", "juce_audio_processors", "juce_audio_utils", "juce_dsp",
    "juce_cryptography",
]

# Same switches as app/CMakeLists.txt, plus the Android share sheet.
DEFINES = [
    "JUCE_WEB_BROWSER=0", "JUCE_USE_CURL=0", "JUCE_USE_FLAC=1", "JUCE_USE_OGGVORBIS=1",
    "JUCE_USE_MP3AUDIOFORMAT=0", "JUCE_CONTENT_SHARING=1",
]


def version():
    text = (ROOT / "CMakeLists.txt").read_text()
    return re.search(r"project\(OHMPACKS VERSION ([0-9.]+)", text).group(1)


def version_code(v):
    major, minor, patch = (int(x) for x in (v.split(".") + ["0", "0"])[:3])
    return major * 10000 + minor * 100 + patch


def app_sources():
    """The app's sources, in the order app/CMakeLists.txt lists them."""
    text = (ROOT / "app" / "CMakeLists.txt").read_text()
    cpps = re.findall(r"Source/(\w+\.cpp)", text)
    src = ROOT / "app" / "Source"
    return [src / c for c in cpps] + sorted(src.glob("*.h"))


def core_sources():
    return sorted((ROOT / "core" / "src").glob("*.cpp")) + sorted((ROOT / "core" / "include" / "ohm").glob("*.h"))


def file_xml(path, ident, compile_it=True, resource=False):
    return (f'      <FILE id="{ident}" name="{path.name}" compile="{1 if compile_it and path.suffix == ".cpp" else 0}" '
            f'resource="{1 if resource else 0}" file={quoteattr(str(path))}/>')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--juce", required=True, help="JUCE checkout (the folder that holds modules/)")
    ap.add_argument("--out", required=True, help="folder for OHMPACKS.jucer and Builds/Android")
    ap.add_argument("--keystore", default="${user.home}/.android/debug.keystore")
    ap.add_argument("--storepass", default="android")
    ap.add_argument("--alias", default="androiddebugkey")
    ap.add_argument("--keypass", default="android")
    args = ap.parse_args()

    out = pathlib.Path(args.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    modules = pathlib.Path(args.juce).resolve() / "modules"
    v = version()

    app = "\n".join(file_xml(p, f"a{i}") for i, p in enumerate(app_sources()))
    core = "\n".join(file_xml(p, f"c{i}") for i, p in enumerate(core_sources()))
    icon = file_xml(ROOT / "app" / "Resources" / "icon.png", "icon", compile_it=False)
    module_list = "\n".join(f'    <MODULE id="{m}" showAllCode="1" useLocalCopy="0" useGlobalPath="0"/>' for m in MODULES)
    module_paths = "\n".join(f'        <MODULEPATH id="{m}" path={quoteattr(str(modules))}/>' for m in MODULES)
    include = quoteattr(str(ROOT / "core" / "include"))
    defines = "&#10;".join(DEFINES + [f'JUCE_APPLICATION_NAME_STRING="OHMPACKS"', f'JUCE_APPLICATION_VERSION_STRING="{v}"']).replace('"', "&quot;")

    jucer = f'''<?xml version="1.0" encoding="UTF-8"?>

<JUCERPROJECT id="OhmPk1" name="OHMPACKS" projectType="guiapp" version="{v}"
              bundleIdentifier="com.ohmpacks.studio" companyName="OHMPACKS"
              cppLanguageStandard="20" useAppConfig="0" addUsingNamespaceToJuceHeader="0"
              defines="{defines}" jucerFormatVersion="1">
  <MAINGROUP id="OhmMain" name="OHMPACKS">
    <GROUP id="OhmApp" name="App">
{app}
{icon}
    </GROUP>
    <GROUP id="OhmCore" name="Core">
{core}
    </GROUP>
  </MAINGROUP>
  <MODULES>
{module_list}
  </MODULES>
  <EXPORTFORMATS>
    <ANDROIDSTUDIO targetFolder="Builds/Android" androidMinimumSDK="24" androidTargetSDK="34"
                   androidVersionCode="{version_code(v)}" microphonePermissionNeeded="1"
                   androidEnableContentSharing="1" androidScreenOrientation="unspecified"
                   smallIcon="icon" bigIcon="icon"
                   androidKeyStore={quoteattr(args.keystore)} androidKeyStorePass={quoteattr(args.storepass)}
                   androidKeyAlias={quoteattr(args.alias)} androidKeyAliasPass={quoteattr(args.keypass)}>
      <CONFIGURATIONS>
        <CONFIGURATION isDebug="1" name="Debug" headerPath={include} recommendedWarnings="LLVM"/>
        <CONFIGURATION isDebug="0" name="Release" headerPath={include} optimisation="3"
                       androidArchitectures="arm64-v8a armeabi-v7a x86_64"/>
      </CONFIGURATIONS>
      <MODULEPATHS>
{module_paths}
      </MODULEPATHS>
    </ANDROIDSTUDIO>
  </EXPORTFORMATS>
</JUCERPROJECT>
'''
    (out / "OHMPACKS.jucer").write_text(jucer)
    print(out / "OHMPACKS.jucer")


if __name__ == "__main__":
    main()
