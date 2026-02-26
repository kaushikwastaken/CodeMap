package main

import (
	"fmt"
	"strings"
)

type Config struct {
	Name  string
	Debug bool
}

type Runner interface {
	Run() error
}

func NewConfig(name string) *Config {
	return &Config{Name: name}
}

func (c *Config) Run() error {
	fmt.Println(strings.ToUpper(c.Name))
	return nil
}

func main() {
	cfg := NewConfig("demo")
	cfg.Run()
}
