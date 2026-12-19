# RadarAlarm
Radar based security system using a RD-03D sensor and a ESP32C6 board

Herkömmliche Sicherheitssysteme für den Heimbereich weisen einen entscheidenden Schwachpunkt auf. PIR-Sensoren (Passiv-Infrarot-Sensoren) – das Herzstück der meisten Sicherheitssysteme – sind dafür bekannt, dass sie häufig Fehlalarme auslösen. Diese können durch Haustiere, sich bewegende Vorhänge, Temperaturschwankungen oder sogar durch einfallendes Sonnenlicht verursacht werden. Zudem sind sie in ihrer Reichweite begrenzt und lassen sich leicht von langsam agierenden Eindringlingen oder Personen in dicker Kleidung täuschen, die ihre Körperwärme verbirgt.

Hier kommt die Radartechnologie ins Spiel – dasselbe Prinzip, das auch im militärischen Bereich und bei autonomen Fahrzeugen eingesetzt wird. Im Gegensatz zu PIR-Sensoren, die auf Wärmesignaturen reagieren, erfasst Radar aktiv Bewegungen, Entfernungen und sogar Geschwindigkeiten – und das mit millimetergenauer Präzision.

Genau hier setzt mein System an. Durch die Kombination des präzisen mmWave-Radarsensors RD-03D mit der leistungsfähigen Konnektivität und Rechenkapazität des Beetle ESP32-C6 habe ich eine kompakte, batteriebetriebene Sicherheitslösung entwickelt. Sie ermöglicht die Erkennung von Eindringlingen in Echtzeit, sendet intelligente Benachrichtigungen und bietet eine visuelle Darstellung der Radardaten über ein Web-Dashboard. Im Gegensatz zu handelsüblichen Systemen kann diese Eigenbau-Lösung mehrere sich bewegende Objekte gleichzeitig erfassen, deren Verhalten analysieren und Fehlalarme durch intelligente Filterung auf ein Minimum reduzieren. Das System ist für den Innen- und Außenbereich konzipiert, zeichnet sich durch eine lange Batterielaufzeit sowie Wetterfestigkeit aus und lässt sich zudem vollständig in „Home Assistant“ integrieren, um smarte Automatisierungen zu ermöglichen.

Das System wurde ursprünglich veröffentlicht von Nickson Kiprotich (tech_nickk) unter https://www.hackster.io/tech_nickk/radar-based-home-security-system-using-rd-03d-and-esp32-c6-72fd6e bzw. https://www.instructables.com/Radar-Based-Home-Security-System-Using-RD-03D-and-

Ich habe viele Verbesserungen bzw. Fehlerkorrekturen eingearbeitet, so dass der Arduino Sketch nun weitgehend fehlerfrei läuft. Zur technischen Ausführung und zum Download der Gehäusedateien siehe unter den angegebenen Webseiten.
