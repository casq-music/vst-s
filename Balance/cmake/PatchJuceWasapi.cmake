# Parche pequeño a JUCE (solo para Balance): en "Windows Audio" (modo compartido) JUCE mostraba
# únicamente la frecuencia del mezclador de Windows (ej. 48000). Windows sí puede convertir la
# frecuencia en ese modo (AUTOCONVERTPCM, que JUCE ya activa), así que se listan todas.
set(file "${JUCE_SRC}/modules/juce_audio_devices/native/juce_WASAPI_windows.cpp")
file(READ "${file}" content)
set(old "                if (nearestFormat != nullptr)\n                    rate = (double) nearestFormat->nSamplesPerSec;")
set(new "                if (nearestFormat != nullptr && ! supportsSampleRateConversion (deviceMode))\n                    rate = (double) nearestFormat->nSamplesPerSec;")
string(FIND "${content}" "${old}" pos)
if(pos EQUAL -1)
    string(FIND "${content}" "${new}" done)
    if(done EQUAL -1)
        message(FATAL_ERROR "No se pudo aplicar el parche de WASAPI a JUCE")
    endif()
else()
    string(REPLACE "${old}" "${new}" content "${content}")
    file(WRITE "${file}" "${content}")
    message(STATUS "Parche WASAPI aplicado (todas las frecuencias en modo compartido)")
endif()
