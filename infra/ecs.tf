resource "aws_ecr_repository" "app" {
  for_each     = local.images
  name         = "${local.name}/${each.key}"
  force_delete = true
}

resource "aws_cloudwatch_log_group" "app" {
  for_each          = toset(["gateway", "simulator", "console", "migrate", "observability"])
  name              = "/ecs/${local.name}/${each.key}"
  retention_in_days = 1
}

resource "aws_iam_role" "execution" {
  name = "${local.name}-execution"
  assume_role_policy = jsonencode({
    Version   = "2012-10-17"
    Statement = [{ Effect = "Allow", Action = "sts:AssumeRole", Principal = { Service = "ecs-tasks.amazonaws.com" } }]
  })
}

resource "aws_iam_role_policy_attachment" "execution" {
  role       = aws_iam_role.execution.name
  policy_arn = "arn:aws:iam::aws:policy/service-role/AmazonECSTaskExecutionRolePolicy"
}

resource "aws_iam_role_policy" "secrets" {
  name = "read-app-secret"
  role = aws_iam_role.execution.id
  policy = jsonencode({
    Version   = "2012-10-17"
    Statement = [{ Effect = "Allow", Action = "secretsmanager:GetSecretValue", Resource = aws_secretsmanager_secret.app.arn }]
  })
}

resource "aws_ecs_cluster" "main" {
  name = local.name
}

locals {
  # One entry per task; a task can hold several containers that share localhost.
  tasks = {
    simulator = [{ name = "simulator", port = 8443, secrets = ["TLS_CERT_PEM", "TLS_KEY_PEM"], env = {} }]
    gateway = [{ name = "gateway", port = 9100, secrets = ["DATABASE_URL", "TLS_CA_PEM"], env = {
      VENUE_HOST    = "simulator.${local.namespace}"
      IDLE_STRATEGY = "sleep" # half a vCPU: spinning threads would be throttled
    } }]
    console = [{ name = "console", port = 8080, secrets = ["DATABASE_URL", "TLS_CA_PEM"], env = {
      GATEWAY_URL = "http://gateway.${local.namespace}:9100"
      VENUE_URL   = "https://simulator.${local.namespace}:8443"
    } }]
    migrate = [{ name = "migrate", port = null, secrets = ["DATABASE_URL"], env = {} }]
    observability = [
      { name = "prometheus", port = 9090, secrets = [], env = {} },
      { name = "grafana", port = 3000, secrets = [], env = { PROMETHEUS_URL = "http://localhost:9090" } },
    ]
  }
  services = {
    simulator     = { discover = true, target = null }
    gateway       = { discover = true, target = null }
    console       = { discover = true, target = "console" }
    observability = { discover = false, target = "grafana" }
  }
}

resource "aws_ecs_task_definition" "app" {
  for_each                 = local.tasks
  family                   = "${local.name}-${each.key}"
  requires_compatibilities = ["FARGATE"]
  network_mode             = "awsvpc"
  cpu                      = 512
  memory                   = 1024
  execution_role_arn       = aws_iam_role.execution.arn
  container_definitions = jsonencode([for c in each.value : {
    name         = c.name
    image        = "${aws_ecr_repository.app[c.name].repository_url}:latest"
    essential    = true
    stopTimeout  = 2
    portMappings = c.port == null ? [] : [{ containerPort = c.port }]
    environment  = [for k, v in c.env : { name = k, value = v }]
    secrets      = [for s in c.secrets : { name = s, valueFrom = "${aws_secretsmanager_secret.app.arn}:${s}::" }]
    logConfiguration = {
      logDriver = "awslogs"
      options = {
        awslogs-group         = aws_cloudwatch_log_group.app[each.key].name
        awslogs-region        = var.region
        awslogs-stream-prefix = c.name
      }
    }
  }])
}

resource "aws_service_discovery_service" "app" {
  for_each = { for name, s in local.services : name => s if s.discover }
  name     = each.key
  dns_config {
    namespace_id = aws_service_discovery_private_dns_namespace.main.id
    dns_records {
      type = "A"
      ttl  = 5
    }
  }
}

resource "aws_ecs_service" "app" {
  for_each        = local.services
  name            = each.key
  cluster         = aws_ecs_cluster.main.id
  task_definition = aws_ecs_task_definition.app[each.key].arn
  desired_count   = var.desired_count
  launch_type     = "FARGATE"
  # Never two at once: a FIX session has one owner, and the simulator keeps its state in memory.
  deployment_minimum_healthy_percent = 0
  deployment_maximum_percent         = 100
  network_configuration {
    subnets          = aws_subnet.public[*].id
    security_groups  = [aws_security_group.tasks.id]
    assign_public_ip = true
  }
  dynamic "service_registries" {
    for_each = each.value.discover ? [1] : []
    content {
      registry_arn = aws_service_discovery_service.app[each.key].arn
    }
  }
  dynamic "load_balancer" {
    for_each = each.value.target == null ? [] : [each.value.target]
    content {
      target_group_arn = aws_lb_target_group.web[load_balancer.value].arn
      container_name   = load_balancer.value
      container_port   = aws_lb_target_group.web[load_balancer.value].port
    }
  }
  depends_on = [
    aws_lb_listener.web, aws_secretsmanager_secret_version.app,
    aws_iam_role_policy.secrets, aws_iam_role_policy_attachment.execution,
  ]
}

output "registry" { value = split("/", aws_ecr_repository.app["gateway"].repository_url)[0] }
output "console_url" { value = "http://${aws_lb.main.dns_name}" }
output "grafana_url" { value = "http://${aws_lb.main.dns_name}:3000" }
output "cluster" { value = aws_ecs_cluster.main.name }
output "task_network" {
  value = "awsvpcConfiguration={subnets=[${join(",", aws_subnet.public[*].id)}],securityGroups=[${aws_security_group.tasks.id}],assignPublicIp=ENABLED}"
}
