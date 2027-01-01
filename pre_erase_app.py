Import("env")

def before_upload(source, target, env):
    port = env.GetProjectOption("upload_port", "COM12")
    python_exe = env.subst("$PYTHONEXE")
    esptool_py = env.subst("$OBJCOPY").replace("xtensa-esp32s3-elf-objcopy.exe", "")
    # Вызываем встроенный esptool из пакета PlatformIO
    uploader = env.subst("$UPLOADER")
    print("Предварительная очистка области прошивки (0x20000 - 0x220000) без затирания NVS и LittleFS...")
    env.Execute(f'"{python_exe}" "{uploader}" --chip esp32s3 --port {port} --baud 460800 erase-region 0x20000 0x200000')

env.AddPreAction("upload", before_upload)
