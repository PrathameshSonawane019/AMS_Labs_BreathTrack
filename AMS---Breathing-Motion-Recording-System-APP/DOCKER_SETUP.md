# Local Docker Setup

This guide is only for local development using `docker-compose.yml`.

For production deployment with external DB, use `PRODUCTION_DEPLOYMENT.md`.

## Prerequisites

- Docker Desktop (Windows/Mac) or Docker Engine + Compose (Linux)

## Start Local Stack

```bash
docker compose up -d --build
```

Services started:
- `database` (PostgreSQL in Docker)
- `backend` (FastAPI)
- `frontend` (React build on Nginx)

## URLs

- Frontend: `http://localhost:3000`
- Backend API: `http://localhost:8000`
- API Docs: `http://localhost:8000/docs`
- PostgreSQL: `localhost:5432`

## Common Local Commands

Start:
```bash
docker compose up -d
```

Rebuild after changes:
```bash
docker compose up -d --build
```

Stop:
```bash
docker compose down
```

Stop and remove DB volume:
```bash
docker compose down -v
```

Logs:
```bash
docker compose logs -f
docker compose logs -f backend
docker compose logs -f frontend
docker compose logs -f database
```

## Local Environment Values

Defaults in local mode:
- `DB_HOST=database`
- `DB_PORT=5432`
- `DB_NAME=breathsense`
- `DB_USER=breathsense_user`
- `DB_PASSWORD=root`

These values come from Compose environment/defaults and `.env.local`.

## Quick Troubleshooting

Database not ready:
```bash
docker compose restart backend
```

Port conflict:
- Free the occupied port or remap ports in `docker-compose.yml`.

Full reset:
```bash
docker compose down -v
docker compose up -d --build
```
