/* report.h --- the layout report, a test build (cmake -DLAYOUT_REPORT=ON).
 * Once a page has loaded, it is drawn once more and everything drawn is
 * listed, in paint order, in "layout.txt" beside the app.
 */
#ifndef REPORT_H
#define REPORT_H

#ifdef LAYOUT_REPORT

struct MWContext_;

/* Writes a line while a report is being made; otherwise does nothing. */
extern void report_line(const char *fmt, ...)
	__attribute__((format(printf, 1, 2)));
/* cx's page has loaded: report it when next idle. */
extern void report_page_done(struct MWContext_ *cx);

#define REPORT(...)	report_line(__VA_ARGS__)

#else

#define REPORT(...)	((void)0)

#endif

#endif /* REPORT_H */
