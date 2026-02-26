require 'json'
require_relative 'helper'

module MyApp
  class Application
    def initialize(name)
      @name = name
    end

    def run
      result = Helper.process(@name)
      puts result
    end
  end
end

def main
  app = MyApp::Application.new("demo")
  app.run
end
