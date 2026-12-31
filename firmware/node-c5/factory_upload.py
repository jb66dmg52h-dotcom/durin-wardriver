Import("env")

# With blank otadata the C5 boots factory. pioarduino 55.03.39 selects
# ota_0 when parsing the CSV, including during the late program size check.
FACTORY = "0x20000"


def select_factory(source, target, env):
    env.Replace(ESP32_APP_OFFSET=FACTORY)


env.Replace(ESP32_APP_OFFSET=FACTORY)
env["INTEGRATION_EXTRA_DATA"].update(application_offset=FACTORY)
env.AddPostAction("checkprogsize", select_factory)
env.AddPreAction("upload", select_factory)
