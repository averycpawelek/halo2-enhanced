/* Starts one test of port/compat/console_results in the Mac's small loader (loader.c, console_results.py).
   The test's own main is called here, and its printf comes here: the two forms that the tests print with. */

struct host
{
	void (*print)(const char *text);
	int (*apply)(int (*callback)(int), int value);
};

static host const *g_host;
static char g_line[1024];
static int g_length;

static void put(char c)
{
	if (c == '\n' || g_length == (int)sizeof(g_line) - 1)
	{
		g_line[g_length] = 0;
		g_host->print(g_line);
		g_length = 0;
		if (c == '\n')
			return;
	}
	g_line[g_length++] = c;
}

static void put_number(long number)
{
	char digits[12];
	int count = 0;
	unsigned long left = number < 0 ? 0 - (unsigned long)number : number;
	if (number < 0)
		put('-');
	do
		digits[count++] = (char)('0' + left % 10);
	while (left /= 10);
	while (count)
		put(digits[--count]);
}

/* %s, %d and %ld; anything else is printed as it stands, and its value is passed over */
extern "C" int __cdecl printf(char const *format, ...)
{
	__builtin_va_list values;
	__builtin_va_start(values, format);
	for (; *format; format++)
	{
		if (*format != '%')
		{
			put(*format);
			continue;
		}
		if (*++format == 'l')
			format++;
		if (*format == 's')
			for (char const *text = __builtin_va_arg(values, char const *); *text; text++)
				put(*text);
		else if (*format == 'd')
			put_number(__builtin_va_arg(values, long));
		else
			put('%'), put(*format);
	}
	__builtin_va_end(values);
	return 0;
}

/* A call of a function that the test's files do not have comes here (missing_functions in console_results.py) */
extern "C" void __cdecl console_results_missing(char const *name)
{
	printf("the test calls a function that it does not have: %s\n", name);
	__builtin_trap();
}

extern "C" int __cdecl console_results_main(void);

extern "C" int __cdecl guest_main(host const *h)
{
	g_host = h;
	return console_results_main() ? 0 : 0x3ff; /* what loader.c takes for a pass */
}
