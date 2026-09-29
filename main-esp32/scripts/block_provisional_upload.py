Import("env")


def block_provisional_upload(source, target, environment):
    del source, target, environment
    print(
        "ERROR: This target only compile-checks provisional TWAI pins and cannot be uploaded."
    )
    env.Exit(1)


env.AddPreAction("upload", block_provisional_upload)
