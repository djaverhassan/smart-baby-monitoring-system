"""Use STM32CubeF4's bundled lwIP sources without an RT-Thread adapter."""
from pathlib import Path

Import("env")

if env["PIOENV"] != "bringup":
    package = env.PioPlatform().get_package_dir("framework-stm32cubef4")
    root = Path(package) / "Middlewares/Third_Party/LwIP"
    env.Append(CPPPATH=[str(root / "src/include"), str(root / "system")])
    env.BuildSources("$BUILD_DIR/lwip", str(root / "src"),
                     src_filter="+<core/*.c> +<core/ipv4/*.c> +<netif/ethernet.c>")
