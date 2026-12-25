FROM python:3.12-slim
WORKDIR /app
COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt && useradd --system --uid 10001 venue
COPY venue venue
USER venue
EXPOSE 8443 9878
HEALTHCHECK --interval=5s --timeout=2s --retries=10 CMD python -c "import ssl,urllib.request as u; u.urlopen('https://localhost:8443/healthz', context=ssl._create_unverified_context(), timeout=2)"
CMD ["python", "-m", "venue"]
