# Writes one of sonde's man pages or completion scripts with the built sonde (design 0036):
#   cmake -DSONDE=<sonde> -DCOMMAND=__man -DARGUMENT=sonde -DOUT=<file> -P SondeShellFiles.cmake
execute_process(COMMAND "${SONDE}" "${COMMAND}" "${ARGUMENT}"
    OUTPUT_FILE "${OUT}.tmp"
    ERROR_VARIABLE error
    RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    file(REMOVE "${OUT}.tmp")
    message(FATAL_ERROR "sonde ${COMMAND} ${ARGUMENT} failed (${result}): ${error}")
endif()
file(RENAME "${OUT}.tmp" "${OUT}")
