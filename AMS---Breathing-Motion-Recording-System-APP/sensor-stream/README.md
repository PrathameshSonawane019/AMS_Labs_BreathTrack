# AMS Frontend (`sensor-stream`)

React frontend for the AMS Breathing Motion Recording System.

## Development

From `sensor-stream/`:

```bash
npm install
npm start
```

App runs at `http://localhost:3000`.

## Build

```bash
npm run build
```

The production build output is used by Nginx in `sensor-stream/Dockerfile`.

## Test

```bash
npm test
```

## Notes

- This package is orchestrated from project root via Docker Compose.
- Top-level project docs live in `../README.md`.
