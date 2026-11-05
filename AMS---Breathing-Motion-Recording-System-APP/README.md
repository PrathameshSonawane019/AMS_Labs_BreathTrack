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
keeps only the latest live samples in memory, and forwards chart data to React
at no more than 20 Hz per sensor.

Sensor values are **not written to PostgreSQL** in this commissioning workflow.
Pressing Stop downloads a CSV in the browser. Patient registration/login still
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

