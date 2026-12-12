# AMS - Breathing Motion Recording System

End-to-end full stack application for real-time breathing motion monitoring.

## Project Scope

- Live sensor stream ingestion (ESP32/WebSocket/HTTP)
- Real-time visualization in the React frontend
- Patient registration/login and recording storage
- PostgreSQL persistence
- Docker-based local and production stack
- Kubernetes manifests for deployment automation

## Architecture

- Frontend: React (`sensor-stream/`), built and served by Nginx
- Backend: FastAPI (`main.py`)
- Database: PostgreSQL
- Containers: Docker Compose (local/prod variants)
- Deployment assets: `k8/` + ArgoCD manifest

## Quick Start

### Local (recommended for development)

Windows:
```bash
start.bat
```

Mac/Linux:
```bash
chmod +x start.sh
./start.sh
```

or directly:
```bash
docker compose up -d --build
```

### Production mode (external database)

```bash
docker compose -f docker-compose.prod.yml --env-file .env.prod up -d --build
```

## URLs

- Frontend: `http://localhost:3000`
- Backend API: `http://localhost:8000`
- API docs: `http://localhost:8000/docs`

## BreathTrack live telemetry

The current ESP32 controller uses the versioned binary WebSocket v2 protocol
documented in `../docs/web-telemetry-protocol.md`. FastAPI validates each batch,
keeps the latest samples as a preview cache, and forwards every received sample
to React in complete `sensorBatch` messages. The browser retains all incoming
samples for CSV export. Individual channel charts select up to 20 points per
second. The combined breathing trace uses 100 ms bins. The display refreshes
at 10 Hz, independently of acquisition and recording counts.

Open the [recording dashboard](http://localhost:3000/main) for live comparison.
Connect and zero the optional Vernier before starting the sensor stream. The
**Combined IMU breathing pattern** chart shows relative motion on the left axis
and signed spirometer volume in litres on the right. The offline estimator uses
the downloaded combined CSV. See the [breath comparison guide](../docs/breath-comparison.md).

The dashboard's **Sensors sending data** count requires advancing valid samples
and expires a sensor after 1.5 seconds without new data (checked every 100 ms).
**Sensors reported online** comes from the controller's hub status and is shown
as unavailable if controller updates stop for 3.5 seconds. Recorded sources and
their samples remain selectable and exportable after they stop sending data.

Sensor values are **not written to PostgreSQL** in this commissioning workflow.
Pressing Stop waits for the ESP32 transmit queue to drain and then downloads a
CSV in the browser. The first minute after opening the viewer can be partial;
an uninterrupted 100 Hz stream yields 6,000 received samples per full minute.
Transport losses before the backend are not recovered by browser buffering.
Patient registration/login still
uses PostgreSQL, and the legacy `/recorded-data` route remains available for a
future explicitly enabled recording workflow, but the current frontend does
not call it.

## Documentation Map

- Local Docker workflow: `DOCKER_SETUP.md`
- Production Docker workflow: `PRODUCTION_DEPLOYMENT.md`
- Command cheatsheet: `QUICK_REFERENCE.md`
- Manual non-Docker run: `documentation_server_client_setup.txt`

## Repo Layout

- Backend: `main.py`, `requirements.txt`, `Dockerfile`
- Frontend: `sensor-stream/`
- Compose files: `docker-compose.yml`, `docker-compose.prod.yml`
- Deployment manifests: `k8/`

