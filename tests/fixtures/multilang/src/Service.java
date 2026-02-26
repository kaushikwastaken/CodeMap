import java.util.List;
import java.util.ArrayList;

public class Service {
    private String name;

    public Service(String name) {
        this.name = name;
    }

    public String getName() {
        return this.name;
    }

    public List<String> process(List<String> items) {
        List<String> result = new ArrayList<>();
        for (String item : items) {
            result.add(transform(item));
        }
        return result;
    }

    private String transform(String input) {
        return input.toUpperCase();
    }
}

interface Processor {
    void execute();
}

enum Status {
    ACTIVE,
    INACTIVE,
    PENDING
}
