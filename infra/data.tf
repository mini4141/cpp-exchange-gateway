resource "random_password" "database" {
  length  = 32
  special = false
}

resource "aws_db_subnet_group" "main" {
  name       = local.name
  subnet_ids = aws_subnet.database[*].id
}

resource "aws_db_instance" "main" {
  identifier              = local.name
  engine                  = "postgres"
  engine_version          = "16"
  instance_class          = "db.t4g.micro"
  allocated_storage       = 20
  storage_type            = "gp3"
  storage_encrypted       = true
  db_name                 = "ceg"
  username                = "ceg"
  password                = random_password.database.result
  db_subnet_group_name    = aws_db_subnet_group.main.name
  vpc_security_group_ids  = [aws_security_group.database.id]
  publicly_accessible     = false
  multi_az                = false
  backup_retention_period = 0
  deletion_protection     = false
  skip_final_snapshot     = true
  apply_immediately       = true
}

resource "aws_secretsmanager_secret" "app" {
  name                    = "${local.name}-app"
  recovery_window_in_days = 0
}

resource "aws_secretsmanager_secret_version" "app" {
  secret_id = aws_secretsmanager_secret.app.id
  secret_string = jsonencode({
    DATABASE_URL = "postgresql://ceg:${random_password.database.result}@${aws_db_instance.main.address}:5432/ceg?sslmode=verify-full&sslrootcert=/etc/ssl/rds.pem"
    TLS_CA_PEM   = file("${path.module}/../.local/certs/ca.pem")
    TLS_CERT_PEM = file("${path.module}/../.local/certs/simulator.pem")
    TLS_KEY_PEM  = file("${path.module}/../.local/certs/simulator.key")
  })
}
