FROM postgres:16-alpine
ADD --chmod=644 https://truststore.pki.rds.amazonaws.com/ap-southeast-2/ap-southeast-2-bundle.pem /etc/ssl/rds.pem
COPY migrate.sh seed.sql /db/
COPY migrations /db/migrations
USER postgres
ENTRYPOINT ["/bin/sh", "-c", "sh /db/migrate.sh && psql \"$DATABASE_URL\" -v ON_ERROR_STOP=1 -f /db/seed.sql"]
