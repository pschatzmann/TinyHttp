/**
 * @file serverPDF.ino
 * @author Phil Schatzmann
 * @brief We provide a PDF document which is created by TinyPDF while it is sent to the
 * browser. So we do not need any memory or file for the document.
 * Install https://github.com/pschatzmann/TinyPDF
 * 
 * @copyright Copyright (c) 2027
 * 
 */

#include "HttpServer.h"
#include "TinyPDF.h"

// The desktop build uses a different port, because 80 is reserved
#ifndef HTTP_PORT
#define HTTP_PORT 80
#endif

const char* ssid = "SSID";
const char* password = "PASSWORD";
WiFiServer wifi;
HttpServer server(wifi);

const char* htmlIndex =
    "<!DOCTYPE html><html><body><h1>TinyPDF</h1>"
    "<a href='/report.pdf'>Show report</a></body></html>";

// Writes the document to the client
void createReport(Stream &out) {
    PDFCreator pdf(out);
    pdf.setTitle("Status Report");
    pdf.begin(PDFPageSize::a4());

    pdf.setFont(PDFFont::HelveticaBold, 24);
    pdf.println("Status Report");
    pdf.setFont(PDFFont::Helvetica, 12);
    pdf.print("Uptime: ");
    pdf.print(millis() / 1000);
    pdf.println(" seconds");

    // simple chart
    pdf.setStrokeColor(PDFColor(160));
    pdf.drawRect(70, 160, 400, 200);
    pdf.setStrokeColor(PDFColor(200, 40, 40));
    pdf.setLineWidth(2);
    for (int x = 0; x <= 400; x += 5) {
        float y = 260 - 80 * sin(x * PI / 100);
        if (x == 0) pdf.moveTo(70, y);
        else pdf.lineTo(70 + x, y);
    }
    pdf.stroke();
    pdf.end();
}

void setup() {
    Serial.begin(115200);
    HttpLogger.begin(Serial, tinyhttp::Warning);

    auto report = [](HttpServer *server, const char* requestPath, HttpRequestHandlerLine *hl) {
        // show the document in the browser: use attachment to download it
        server->replyHeader().put("Content-Disposition", "inline; filename=report.pdf");
        // the length is not known in advance: the document ends when the connection is closed
        server->reply("application/pdf", createReport, 200);
    };

    server.on("/", T_GET, "text/html", htmlIndex);
    server.on("/report.pdf", T_GET, report);
    server.begin(HTTP_PORT, ssid, password);
}

void loop() {
    server.copy();
}
