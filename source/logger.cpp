#include <strings.h>
#include <stdarg.h>
#include <string>

#include "logger.h"

#define LOGGER_ENABLED true

#ifdef __PSP__
// stdout is the slow debug tty on the PSP
#define PRINT_TO_CONSOLE false
#else
#define PRINT_TO_CONSOLE true
#endif

FILE * m_file = nullptr;
bool m_enabled = false;

#ifdef __PSP__
// pico.log is a card write like any other (PSPURP card-write safety, lastrun.c): one card writer at a time, nothing
// while the PSP sleeps or below the memory floor (the line is dropped; lastrun notes the low spell)
extern "C" int lr_card_ok(void);
extern "C" int lr_card_begin(const char *who, unsigned timeout_us);
extern "C" void lr_card_end(void);
#define LOG_CARD_BEGIN() if (!lr_card_ok() || !lr_card_begin("pico.log", 1000000)) return
#define LOG_CARD_END() lr_card_end()
#else
#define LOG_CARD_BEGIN()
#define LOG_CARD_END()
#endif

void Logger_Initialize(const char* pathPrefix)
{
    #if LOGGER_ENABLED
    std::string buf(pathPrefix);
    buf.append("pico.log");
    #ifdef __PSP__
    // a stream of its own: other code reopening/closing stderr must not close the log
    m_file = fopen(buf.c_str(), "w");
    #else
    m_file = freopen(buf.c_str(), "w", stderr);
    #endif
    m_enabled = true;
    #endif
}

void Logger_LogOutput(const char * func, size_t line, const char * format, ...)
{
    #if LOGGER_ENABLED
    if (!m_enabled || !m_file)
        return;

    LOG_CARD_BEGIN();
    va_list args;
    va_start(args, format);

    fprintf(m_file, "%s:%zu:\n", func, line);
    vfprintf(m_file, format, args);
    fprintf(m_file, "\n\n");

    fflush(m_file);
    LOG_CARD_END();

    #if PRINT_TO_CONSOLE
	vfprintf(stdout, format, args);
	#endif

    #endif
}

void Logger_Write(const char * format, ...)
{
    #if LOGGER_ENABLED
    if (!m_enabled || !m_file)
        return;
        
    va_list args;
    LOG_CARD_BEGIN();
    va_start(args, format);

    vfprintf(m_file, format, args);

    fflush(m_file);
    LOG_CARD_END();

    #if PRINT_TO_CONSOLE
	va_list args2;
	va_start(args2, format);
	vfprintf(stdout, format, args2);
	fflush(stdout);
	va_end(args2);
	#endif
	va_end(args);
    #endif
}

void Logger_WriteUnformatted(const char * message)
{
    #if LOGGER_ENABLED
    if (!m_enabled || !m_file)
        return;
        
    LOG_CARD_BEGIN();
    fprintf(m_file, "%s", message);

    fflush(m_file);
    LOG_CARD_END();

    #if PRINT_TO_CONSOLE
	fprintf(stdout, "%s", message);
	#endif
    #endif
	#if PRINT_TO_CONSOLE
	fprintf(stdout, "%s", message);
	#endif
}

void Logger_Exit()
{
    #if LOGGER_ENABLED
    if (!m_enabled || !m_file)
        return;

    fclose(m_file);
    #endif
}
